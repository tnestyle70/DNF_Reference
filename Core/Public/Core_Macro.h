#pragma once

// 모듈별 Defines를 어떤 순서로 포함해도 같은 namespace 표기를 사용한다.
#define NS_BEGIN(NAME) namespace NAME {
#define NS_END }

#define NO_COPY(CLASSNAME) \
private: \
	CLASSNAME(const CLASSNAME&) = delete; \
	CLASSNAME& operator=(const CLASSNAME&) = delete;
