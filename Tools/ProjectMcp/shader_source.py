"""소스 한 파일만 분석한다. include 파일을 열거나 매크로를 펼치거나 셰이더를 실행하지 않는다."""
from __future__ import annotations

import json
import re
from typing import NamedTuple

MAX_SOURCE_BYTES = 2 * 1024 * 1024
MAX_RESULT_BYTES = 10 * 1024
MAX_TOKENS = 120_000
MAX_ROWS = 96
MAX_FRAGMENT = 144
_ID = re.compile(r'[A-Za-z_][A-Za-z_0-9]*')
_PROFILE = re.compile(r'(vs|ps|cs|gs|hs|ds|ms|as)_\d+_\d+(?:_level_\d+_\d+)?', re.I)
_LEX = re.compile(
    r'//[^\n]*|/\*.*?(?:\*/|\Z)|"(?:\\.|[^"\\\n])*+"?|'
    r"'(?:\\.|[^'\\\n])*+'?|\s+|[A-Za-z_0-9]+|.", re.S)
_STAGE = {'vertex': 'vs', 'pixel': 'ps', 'fragment': 'ps', 'compute': 'cs',
          'kernel': 'cs', 'geometry': 'gs', 'hull': 'hs', 'domain': 'ds'}
_RESOURCE = re.compile(
    r'(?:RW|RasterizerOrdered)?(?:Texture\w*|Buffer|StructuredBuffer|ByteAddressBuffer)'
    r'|(?:Append|Consume)StructuredBuffer|Sampler\w*|RaytracingAccelerationStructure', re.I)
_QUALIFIERS = frozenset('static const uniform extern shared groupshared volatile precise '
                        'row_major column_major inline linear nointerpolation centroid'.split())


class _Token(NamedTuple):
    word: str
    line: int
    start: int
    end: int


def _fragment(tokens: list[_Token]) -> str:
    """주석과 리터럴 내용을 제외하면서 토큰 사이의 간격은 유지한다."""
    chars = []
    end = 0
    size = 0
    for token in tokens:
        gap = ' ' if chars and token.start != end else ''
        chars.append(gap + token.word[:MAX_FRAGMENT])
        size += len(chars[-1])
        end = token.end
        if size >= MAX_FRAGMENT:
            break
    return ''.join(chars)[:MAX_FRAGMENT]


def _blocks(tokens):
    """선언이나 블록을 한 개씩 반환한다. 중첩된 중괄호는 본문 안에 남긴다."""
    start = depth = 0
    opening = None
    initializer = False
    for index, token in enumerate(tokens):
        if token.word == '=' and not depth:
            initializer = True
        elif token.word == '{':
            if depth == 0:
                opening = index
            depth += 1
        elif token.word == '}' and depth:
            depth -= 1
            if not depth and opening is not None:
                if not initializer:
                    if opening > start:
                        yield tokens[start:opening], tokens[opening + 1:index]
                    start = index + 1
                opening = None
        elif token.word == ';' and not depth:
            initializer = False
            if index > start:
                yield tokens[start:index], None
            start = index + 1


def _parts(tokens):
    start = depth = 0
    for i, token in enumerate(tokens):
        if token.word in ('(', '[', '{'):
            depth += 1
        elif token.word in (')', ']', '}'):
            depth = max(0, depth - 1)
        elif not depth and token.word == ',':
            yield tokens[start:i]
            start = i + 1
    yield tokens[start:]


def _register(tokens):
    for i, token in enumerate(tokens):
        if token.word.lower() == 'register' and i + 3 < len(tokens) and tokens[i + 1].word == '(':
            for j in range(i + 3, min(len(tokens), i + 9)):
                if tokens[j].word == ')':
                    return {'register': _fragment(tokens[i + 2:j])}
    return {}


def _declarations(tokens, buffer=''):
    i = 0
    while i < len(tokens) and tokens[i].word in _QUALIFIERS:
        i += 1
    if i + 1 >= len(tokens) or not _ID.fullmatch(tokens[i].word):
        return
    base = tokens[i].word
    if base in ('struct', 'typedef', 'namespace', 'return'):
        return
    i += 1
    if tokens[i].word == '<':
        i += 1
        while i < len(tokens) and tokens[i].word != '>':
            i += 1
        i += 1
    kind = 'resources' if _RESOURCE.fullmatch(base) else 'constants'
    type_name = _fragment(tokens[:i])
    for part in _parts(tokens[i:]):
        if not part or not _ID.fullmatch(part[0].word) or (len(part) > 1 and part[1].word == '('):
            continue
        row = dict(name=part[0].word[:128], type=type_name, line=part[0].line, **_register(part))
        if buffer:
            row['buffer'] = buffer
        equal = next((i for i, t in enumerate(part) if t.word == '='), None)
        if equal is not None:
            row['default'] = _fragment(part[equal + 1:])
        if len(part) > 1 and part[1].word == '[':
            end = next((j for j, t in enumerate(part) if t.word == ']'), 1)
            row['array'] = _fragment(part[1:end + 1])
        yield kind, row


def _stages(tokens):
    for i, token in enumerate(tokens):
        if i + 2 >= len(tokens):
            break
        profile = _PROFILE.fullmatch(token.word)
        if not profile:
            continue
        if i and tokens[i - 1].word.lower() == 'compile':
            entry = i + 1
        elif (i >= 2 and tokens[i - 2].word.lower() == 'compileshader'
              and tokens[i - 1].word == '(' and tokens[i + 1].word == ','):
            entry = i + 2
        else:
            continue
        if entry + 1 < len(tokens) and _ID.fullmatch(tokens[entry].word) and tokens[entry + 1].word == '(':
            yield dict(stage=profile[1].lower(), profile=token.word[:64],
                       entry=tokens[entry].word[:128], line=token.line)


def _entry(header, body, bindings, pass_name, writable):
    # 반환 형식 앞에 적는 특성의 괄호와 함수 인수의 괄호를 구분한다.
    offset = 0
    group = None
    shader = None
    while offset < len(header) and header[offset].word == '[':
        end = offset + 1
        while end < len(header) and header[end].word != ']':
            end += 1
        attr = header[offset + 1:end]
        if len(attr) >= 4 and attr[1].word == '(' and attr[-1].word == ')':
            if attr[0].word.lower() == 'numthreads':
                values = [_fragment(p) for p in _parts(attr[2:-1])]
                if len(values) == 3:
                    group = [int(n) if n.isdecimal() and len(n) <= 8 else n for n in values]
            elif attr[0].word.lower() == 'shader':
                shader = _STAGE.get(attr[2].word.lower())
        offset = end + 1

    opening = next((i for i in range(offset, len(header)) if header[i].word == '('), None)
    if opening is None or opening < offset + 2:
        return
    name = header[opening - 1]
    bound = bindings.get(name.word)
    if pass_name and not bound:
        return
    stage = bound or shader or ('cs' if group else None)
    if not stage:
        stage_hint = re.fullmatch(r'(VS|PS|CS|GS|HS|DS)(?:_.*|Main)?', name.word, re.I)
        if stage_hint:
            stage = stage_hint[1].lower()
        elif header[-1].word.lower().startswith('sv_target'):
            stage = 'ps'
        elif name.word.lower() == 'main':
            stage = 'unknown'
        else:
            return

    row = dict(name=name.word[:128], stage=stage, line=name.line,
               signature=_fragment(header[offset:]), returns=[])
    if group:
        row['numthreads'] = group
    for i, token in enumerate(body):
        if token.word == 'return':
            kind, pos = 'returns', i + 1
        elif token.word in writable and i + 1 < len(body) and body[i + 1].word == '[':
            kind, pos = 'writes', i
        else:
            continue
        end = pos
        while end < min(pos + 64, len(body)) and body[end].word != ';':
            end += 1
        fragment = body[pos:end]
        if kind == 'writes' and not any(a.word == ']' and b.word == '=' and c.word != '='
                                        for a, b, c in zip(fragment, fragment[1:], fragment[2:])):
            continue
        item = dict(line=token.line, expression=_fragment(fragment))
        values = row.setdefault(kind, [])
        if len(values) == 3:
            values.pop()
        values.append(item)
    return row


def _bounded(result):
    # 각 항목의 첫 줄을 담을 공간을 확보한 다음 세부 결과를 추가한다.
    rows = {k: v for k, v in result.items() if isinstance(v, list) and k != 'notes'}
    result.update({key: [] for key in rows})
    used = len(json.dumps(result))
    for i in range(max(map(len, rows.values()), default=0)):
        for key, items in rows.items():
            if i >= len(items):
                continue
            size = len(json.dumps(items[i])) + 2
            if used + size <= MAX_RESULT_BYTES:
                result[key].append(items[i])
                used += size
            else:
                result['truncated'] = True
    return result


def inspect_source(text: str, pass_name: str = '') -> dict:
    """UTF-8 기준 2MiB까지 검사한다. 패스 이름은 대소문자까지 비교하고 줄 번호는 1부터 센다."""
    if not isinstance(text, str) or not isinstance(pass_name, str):
        raise TypeError('text and pass_name must be strings')
    if len(text) > MAX_SOURCE_BYTES or len(text.encode('utf-8')) > MAX_SOURCE_BYTES:
        raise ValueError('Shader source exceeds 2 MiB.')
    if len(pass_name) > 128:
        raise ValueError('Pass name exceeds 128 characters.')
    text = text.lstrip('\ufeff').replace('\r\n', '\n').replace('\r', '\n')
    result = {k: [] for k in ('passes', 'entries', 'techniques', 'includes', 'defines',
                               'resources', 'buffers', 'constants', 'structs')}
    result['limits'] = dict(sourceBytes=MAX_SOURCE_BYTES, tokens=MAX_TOKENS, sectionRows=MAX_ROWS,
                            fragmentChars=MAX_FRAGMENT, resultBytes=MAX_RESULT_BYTES)
    result['truncated'] = False
    result['notes'] = ['소스에 적힌 선언과 대표 위치만 표시한다. include와 전처리 분기, 실제 바인딩과 픽셀 출력은 확인하지 않는다.']

    def add(section, row):
        if len(result[section]) < MAX_ROWS:
            result[section].append(row)
        else:
            result['truncated'] = True

    tokens = []
    bindings = {}
    line = 1
    skip_until = 0
    for match in _LEX.finditer(text):
        word = match[0]
        current = line
        line += word.count('\n')
        if match.start() < skip_until or word.isspace() or word.startswith(('//', '/*')):
            continue
        if word == '#':
            end = text.find('\n', match.end())
            end = len(text) if end < 0 else end
            directive = text[match.end():min(end, match.end() + 1024)].strip()
            while end < len(text) and text[end - 1] == '\\':
                nxt = text.find('\n', end + 1)
                end = len(text) if nxt < 0 else nxt
            skip_until = end
            include = re.match(r'include\s*(?:"([^"]+)"|<([^>]+)>)', directive)
            define = re.match(r'define\s+(\w+)\b(.*)', directive)
            pragma = re.match(r'pragma\s+(\w+)\s+(\w+)', directive)
            if include:
                add('includes', dict(name=(include[1] or include[2])[:256], line=current))
            elif define:
                value = define[2].split('//')[0].split('/*')[0].strip()
                if not any(c in value for c in ('"', "'")):
                    add('defines', dict(name=define[1][:128], value=value[:MAX_FRAGMENT], line=current))
            elif pragma and pragma[1].lower() in _STAGE and not pass_name:
                bindings[pragma[2]] = _STAGE[pragma[1].lower()]
            continue
        if word.startswith(('"', "'")):
            if len(tokens) < 3 or [t.word.lower() for t in tokens[-3:]] != ['[', 'shader', '(']:
                continue
            word = word.strip('"')
        if len(tokens) >= MAX_TOKENS:
            result['truncated'] = True
            break
        tokens.append(_Token(word, current, match.start(), match.end()))

    functions = []
    for head, body in _blocks(tokens):
        tag = head[0].word.lower()
        label = head[1].word[:128] if len(head) > 1 else ''
        if body is not None and re.fullmatch(r'technique(?:10|11)?', tag):
            technique = dict(name=label, line=head[0].line)
            for part, instructions in _blocks(body):
                if part[0].word.lower() != 'pass' or instructions is None:
                    continue
                name = part[1].word if len(part) > 1 else ''
                if pass_name and name != pass_name:
                    continue
                stages = list(_stages(instructions))
                if len(stages) > 8:
                    result['truncated'] = True
                add('passes', dict(name=name[:128], line=part[0].line, technique=label, stages=stages[:8]))
                for stage in stages:
                    bindings[stage['entry']] = stage['stage']
            if not pass_name or any(p['technique'] == label for p in result['passes']):
                add('techniques', technique)
        elif tag in ('cbuffer', 'tbuffer', 'struct') and body is not None:
            decl = dict(name=label, line=head[0].line, **_register(head))
            if tag == 'struct':
                fields = []
                for h, _ in _blocks(body):
                    if len(fields) == 12:
                        result['truncated'] = True
                        break
                    fields.append(dict(line=h[0].line, declaration=_fragment(h)))
                decl['fields'] = fields
                add('structs', decl)
            else:
                add('buffers', decl)
                for fields, _ in _blocks(body):
                    for kind, row in _declarations(fields, label):
                        add(kind, row)
        elif body is None or _RESOURCE.fullmatch(head[0].word):
            for kind, row in _declarations(head):
                add(kind, row)
        else:
            functions.append((head, body))

    writable = {r['name'] for r in result['resources'] if 'RW' in r['type']}
    for head, body in functions:
        entry = _entry(head, body, bindings, pass_name, writable)
        if entry:
            add('entries', entry)
    if pass_name and not result['passes']:
        result['notes'].append('요청한 이름의 패스를 이 소스에서 찾지 못했다.')
    return _bounded(result)

