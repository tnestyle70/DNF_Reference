#include "Cook.h"
#include <regex>
#include <sstream>

namespace Cook
{
    namespace
    {
        const vector<string> Jobs{"제국기사 · 브레이커", "웨펀마스터", "검귀"};

        static string Escape(const string& text)
        {
            string out;
            for (char c : text)
            {
                switch (c)
                {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '"': out += "&quot;"; break;
                default: out += c;
                }
            }
            return out;
        }

        static string Buttons(const vector<pair<string, string>>& items)
        {
            string html = R"(<button data-value="" aria-pressed="true">전체</button>)";
            for (const auto& [value, label] : items)
            {
                html += "<button data-value=\"" + Escape(value) + "\" aria-pressed=\"false\">" + Escape(label) + "</button>";
            }
            return html;
        }

        struct Card
        {
            int group;
            int order;
            string html;
        };

        static string Render_Card(const fs::path& folder, const Json& row, const string& key, int job, int gate, int phase)
        {
            static const regex png(R"(^[\w.-]+\.png$)", regex::icase);
            auto image = [&](const string& file)
            {
                Require(regex_match(file, png) && fs::is_regular_file(folder / file), "캡처 PNG를 찾을 수 없습니다 · " + file);
                return file;
            };
            auto tick = [](const Json& value)
            {
                Require(value.is_number_integer() && value >= 0 && value <= INT_MAX, "캡처 시각");
                return value.get<int>();
            };
            const string action = row.at("action"), name = Escape(row.at("name").get<string>());
            const string category = gate ? to_string(phase) + "페이즈" : Jobs.at(job);
            const string title = (gate ? Escape(key) + " · " + category : category + " · " + Escape(key)) + " · " + name;
            const int sample = tick(row.at("sample"));
            Json frames = row.value("samples", Json::array());
            Require(frames.is_array(), "틱별 표본 목록");
            stable_sort(frames.begin(), frames.end(), [&](const Json& a, const Json& b) {return tick(a.at("tick")) < tick(b.at("tick"));});
            frames.push_back({{"file",action + ".png"}, {"tick",sample}, {"label","편집기"}});
            string primary, buttons;
            for (const auto& frame : frames)
            {
                const int time = tick(frame.at("tick"));
                const auto file = image(frame.at("file").get<string>());
                const string label = Escape(frame.value("label", ""));
                const string caption = label + (label.empty() ? "" : " ") + to_string(time) + "틱";
                const bool selected = primary.empty() && time == sample;
                if (selected) primary = file;
                buttons += "<button data-file=\"" + file + "\" aria-pressed=\"" + (selected ? "true" : "false")
                    + "\" title=\"" + caption + "\">" + caption + "</button>";
            }
            string info = action, detail, duration, filter;
            if (gate)
            {
                info += " · " + row.at("formation").get<string>();
                detail = info;
                filter = "data-gate=\"" + to_string(gate) + "\" hidden";
            }
            else
            {
                const string motion = row.value("motion", "");
                duration = "전체 " + to_string(tick(row.at("ticks"))) + "틱";
                const string effect = row.at("effect");
                if (!effect.empty()) info += " · " + effect;
                if (!motion.empty())
                {
                    info += " · " + motion;
                    detail = "클립 · " + motion;
                }
                info += " · " + duration;
                filter = "data-job=\"" + to_string(job) + "\" data-key=\"" + Escape(key) + "\"";
            }
            return "<article " + filter + " data-title=\"" + title + "\" data-info=\"" + Escape(info) + "\">"
                "<h2><kbd>" + Escape(key) + "</kbd>" + name + "<small>" + category + "</small></h2>"
                "<a class=\"picture\" href=\"" + primary + "\" aria-label=\"" + title + " 크게 보기\">"
                "<img alt=\"" + title + "\" loading=\"lazy\" decoding=\"async\" src=\"" + primary + "\"></a>"
                "<div class=\"meta\"><div class=\"frames\" role=\"group\" aria-label=\"" + title + " 표본 선택\">" +
                buttons + "</div>" + (gate ? "" : "<span>" + duration + "</span>") + "</div>" +
                (detail.empty() ? "" : "<div class=\"detail\">" + Escape(detail) + "</div>") + "</article>\n";
        }
    }

    void Review_SkillFrames(const vector<string>& args)
    {
        const auto folder = args.empty() ? fs::path("out/StudioValidation/skills") : fs::u8path(args.at(0));
        auto captures = Read_Json(folder / "index.json");
        Json bosses = fs::exists(folder / "bosses.json") ? Read_Json(folder / "bosses.json") : Json::array();
        Require(captures.is_array() && !captures.empty() && bosses.is_array(), "캡처 목록");
        vector<string> order{"Q","W","E","R","T","Y","Ctrl","A","S","D","F","G","H","Alt","Space"};
        set<int> jobs, gates, used;
        vector<Card> cards;
        for (const auto& row : captures)
        {
            const string key = row.at("key");
            auto it = find_if(order.begin(), order.end(), [&](const string& s) { return !_stricmp(s.c_str(), key.c_str()); });
            const int slot = static_cast<int>(it - order.begin());
            if (it == order.end()) order.push_back(key);
            Require(row.at("job").is_number_integer() && row.at("job") >= 0 && row.at("job") < Jobs.size(), "스킬 직업 번호");
            const int job = row.at("job");
            jobs.insert(job);
            used.insert(slot);
            cards.push_back({slot, job, Render_Card(folder, row, order.at(slot), job, 0, 0)});
        }
        for (const auto& row : bosses)
        {
            for (const auto* key : {"gate", "phase"})
            {
                const auto& field = row.at(key);
                Require(field.is_number_integer() && field > 0 && field <= INT_MAX, "관문과 단계");
            }
            const int gate = row.at("gate"), phase = row.at("phase");
            gates.insert(gate);
            cards.push_back({gate, phase, Render_Card(folder, row, to_string(gate) + "관문", 0, gate, phase)});
        }
        auto lessCard = [](const Card& a, const Card& b) { return tie(a.group,a.order) < tie(b.group,b.order); };
        auto middle = cards.begin() + captures.size();
        stable_sort(cards.begin(), middle, lessCard);
        stable_sort(middle, cards.end(), lessCard);
        vector<pair<string,string>> jobKeys, gateKeys, keys;
        for (int id : jobs) jobKeys.emplace_back(to_string(id), Jobs.at(id));
        for (int id : gates) gateKeys.emplace_back(to_string(id), to_string(id) + "관문");
        for (int id : used) keys.emplace_back(order.at(id), order.at(id));
        string articles;
        for (const auto& card : cards) articles += card.html;
        // 출력물의 스크립트는 브라우저 안에서 표본을 고르는 역할만 맡는다.
        const string html = R"HTML(<!doctype html>
<html lang="ko">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>직업별 스킬 비교)HTML" + (bosses.empty() ? string() : string(" · 베누스 관문")) + R"HTML( · Action Workbench</title>
<style>
:root {color-scheme:dark; --muted:#a5b3c5; --line:#303c50; --blue:#86c7ff}
* {box-sizing:border-box}
[hidden] {display:none!important}
body {margin:0;background:#0d1119;color:#f3f7fe;font:14px/1.45 "Malgun Gothic",sans-serif;font-variant-numeric:tabular-nums}
main {max-width:1880px;margin:auto;padding:0 clamp(12px,2.4vw,44px) 36px}
header,.filter,.meta,.frames,h2,.row {display:flex;align-items:center;gap:7px;flex-wrap:wrap}
header {padding:22px 0 15px;gap:16px}
h1,h2,p {margin:0}
h1 {font-size:clamp(21px,2vw,28px);letter-spacing:-.04em}
header small {font:bold 12px/1.5 Consolas,monospace;color:var(--blue);letter-spacing:.12em}
output {margin-left:auto;color:var(--blue);font:bold 17px Consolas,monospace}
nav {position:sticky;top:0;z-index:1;background:#0d1119f7;padding:9px 0 15px;border-bottom:1px solid var(--line)}
.filter+.filter {margin-top:9px}
.filter span {width:45px;color:var(--muted);font-size:13px}
button,a {cursor:pointer;touch-action:manipulation;font:inherit;color:inherit;text-decoration:none}
button {padding:6px 13px;min-width:36px;border:1px solid #354159;border-radius:6px;background:#171f2e}
button:hover,a:hover {border-color:var(--blue);color:#cce9ff}
button:focus-visible,a:focus-visible {outline:3px solid var(--blue);outline-offset:2px}
button[aria-pressed=true] {background:#96d1ff;border-color:#96d1ff;color:#071523;font-weight:bold}
button:disabled {opacity:.4;cursor:default}
#keys button {padding:5px 10px}
.intro {color:var(--muted);margin:12px 0;font-size:13px}
section {display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:16px}
article {border:1px solid var(--line);border-radius:10px;overflow:hidden;background:#161e2a;--accent:#ffc579}
article[data-job="1"] {--accent:#79d6f7}
article[data-job="2"] {--accent:#d1acff}
article[data-gate] {--accent:#ffb8e3}
.detail {padding:0 12px 10px;color:var(--muted);font:12px/1.45 Consolas,"Malgun Gothic",monospace;overflow-wrap:anywhere}
article:hover {border-color:var(--accent)}
h2 {font-size:16px;padding:10px 12px;min-height:48px;letter-spacing:-.02em;word-break:keep-all}
kbd {background:#0c121c;padding:2px 8px;border-radius:5px;color:var(--accent);font:bold 15px/1.5 Consolas,monospace}
h2 small {margin-left:auto;font-size:12px;color:var(--accent)}
.picture {display:block;position:relative;cursor:zoom-in;background:#080c12}
.picture img {display:block;width:100%;aspect-ratio:16/9;object-fit:contain}
.picture:hover::after {content:'크게 보기';position:absolute;right:9px;bottom:8px;background:#07101bdd;padding:5px 10px;border-radius:5px}
.meta {justify-content:space-between;padding:10px 12px;color:var(--muted);font-size:12px}
.frames {gap:5px}
.frames button {padding:4px 8px;color:#d7e1ed;font-size:13px}
.frames button[aria-pressed=true] {background:#233d5a;color:#b0dfff;border-color:#5989b4}
dialog {width:min(96vw,1860px);max-width:none;max-height:97dvh;padding:12px 16px;background:#111a27;color:inherit;border:1px solid #536682;border-radius:10px}
dialog::backdrop {background:#030508ed}
body:has(dialog[open]) {overflow:hidden}
dialog img {display:block;width:100%;height:calc(97dvh - 150px);object-fit:contain;background:#020408;margin:10px 0}
#heading {font-size:17px}
#info,#position {color:var(--muted);font-size:13px}
#position,dialog a {margin-left:auto}
dialog a {color:var(--blue);padding:6px}
@media(max-width:980px) {section {grid-template-columns:repeat(2,minmax(0,1fr));gap:10px} nav {position:static}}
@media(max-width:670px) {section {grid-template-columns:1fr} header small {width:100%} header {gap:4px} .filter {gap:5px}
.filter span {width:100%} dialog img {height:auto;max-height:62dvh} dialog {padding:10px} #heading {width:100%} #position {margin-right:auto;margin-left:0}}
</style>
<main>
<header><small>ACTION WORKBENCH &nbsp; / &nbsp; DX11 WARP</small><h1>직업별 스킬 비교</h1>
<output aria-label="표시 중인 캡처 수">)HTML" + to_string(captures.size()) + R"HTML( / )HTML" + to_string(captures.size()) + R"HTML(</output></header>
<nav aria-label="캡처 필터">
)HTML" + (bosses.empty() ? string() : R"HTML(<div class="filter" id="mode" role="group" aria-label="비교 대상"><span>대상</span>
<button data-value="skill" aria-pressed="true">스킬</button><button data-value="boss" aria-pressed="false">베누스 관문</button></div>
<div class="filter" id="gates" role="group" aria-label="관문" hidden><span>관문</span>)HTML" + Buttons(gateKeys) + R"HTML(</div>)HTML") + R"HTML(
<div class="filter" id="jobs" role="group" aria-label="직업"><span>직업</span>)HTML" + Buttons(jobKeys) + R"HTML(</div>
<div class="filter" id="keys" role="group" aria-label="입력 키"><span>입력 키</span>)HTML" + Buttons(keys) + R"HTML(</div>
</nav>
<p class="intro">틱을 누르면 해당 시점의 게임 화면을, 편집기를 누르면 시퀀서까지 볼 수 있습니다. 이미지를 누르면 확대됩니다.</p>
<p id="empty" hidden>이 조합으로 캡처한 화면이 없습니다.</p>
<section>)HTML" + articles + R"HTML(</section>
</main>
<dialog aria-labelledby="heading">
<div class="row"><strong id="heading"></strong><span id="position"></span>
<button id="prev">← 이전</button><button id="next">다음 →</button><button id="close" autofocus>닫기 Esc</button></div>
<p id="info"></p><img alt="">
<div class="row"><div class="frames"></div><a target="_blank" rel="noopener">원본 PNG ↗</a></div>
</dialog>
<script>(function gallery() {
    const find = selector => document.querySelector(selector);
    const cards = [...document.querySelectorAll('article')];
    const popup = find('dialog');
    let visible = cards.filter(card => !card.hidden), current;
    function choose(parent, button) {
        for (const item of parent.querySelectorAll('button')) {
            item.setAttribute('aria-pressed', item === button);
        }
    }
    for (const filter of document.querySelectorAll('.filter')) {
        filter.onclick = event => {
            const choice = event.target.closest('button');
            if (!choice) return;
            choose(filter, choice);
            const boss = find('#mode [aria-pressed=true]')?.dataset.value === 'boss';
            find('h1').textContent = boss ? '베누스 관문별 패턴' : '직업별 스킬 비교';
            find('#jobs').hidden = find('#keys').hidden = boss;
            const gates = find('#gates');
            if (gates) gates.hidden = !boss;
            const gate = find('#gates [aria-pressed=true]')?.dataset.value;
            const job = find('#jobs [aria-pressed=true]').dataset.value;
            const key = find('#keys [aria-pressed=true]').dataset.value;
            let total = 0;
            visible = cards.filter(card => {
                const inMode = Boolean(card.dataset.gate) === boss;
                if (inMode) ++total;
                card.hidden = !inMode || (boss ? gate && card.dataset.gate !== gate :
                    (job && card.dataset.job !== job) || (key && card.dataset.key !== key));
                return !card.hidden;
            });
            find('output').textContent = visible.length + ' / ' + total;
            find('#empty').hidden = visible.length !== 0;
        };
    }

    function selectFrame(container, button) {
        choose(container.querySelector('.frames'), button);
        container.querySelector('img').src = button.dataset.file;
        container.querySelector('a').href = button.dataset.file;
    }
    for (const card of cards) {
        card.querySelector('.frames').onclick = event => {
            const button = event.target.closest('button');
            if (button) selectFrame(card, button);
        };
        card.querySelector('a').onclick = event => {
            if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
            event.preventDefault();
            open(card);
            popup.showModal();
        };
    }

    function open(card) {
        current = visible.indexOf(card);
        find('#heading').textContent = card.dataset.title;
        find('#info').textContent = card.dataset.info;
        find('#position').textContent = (current + 1) + ' / ' + visible.length;
        find('#prev').disabled = find('#next').disabled = visible.length < 2;
        const frames = card.querySelector('.frames').cloneNode(true);
        popup.querySelector('.frames').replaceWith(frames);
        popup.querySelector('img').alt = card.dataset.title;
        selectFrame(popup, frames.querySelector('[aria-pressed=true]'));
        frames.onclick = event => {
            const button = event.target.closest('button');
            if (button) selectFrame(popup, button);
        };
    }
    const move = delta => open(visible[(current + delta + visible.length) % visible.length]);
    find('#prev').onclick = () => move(-1);
    find('#next').onclick = () => move(1);
    find('#close').onclick = () => popup.close();
    popup.onkeydown = event => {
        if (event.key === 'ArrowRight') move(1);
        if (event.key === 'ArrowLeft') move(-1);
    };
})();</script>
</html>
)HTML";
        const auto target = folder / "index.html";
        Atomic(target, html, Disk_Hash(target));
    }
}
