#pragma once

#include "Studio.h"

NS_BEGIN(DnfStudio)

// 게임의 20 Hz 틱과 별개로 원음 시작 시각은 ms 단위로 유지한다.
struct SEQUENCE_SOUND
{
	string asset, label;
	double startMs{}, endMs{};
	float volume{};
};

struct SOUND_TRACK
{
	double castMs{};
	vector<SEQUENCE_SOUND> cues;
};

bool Is_SequenceSound(string_view id);
void Read_SequenceAudio(Studio& s, map<string, string>& labels, map<string, string>& sources);
vector<SEQUENCE_SOUND> Sequence_Sounds(const Studio& s, const Json& take);
vector<SEQUENCE_SOUND> Effect_Sounds(const Studio& s, const string& action);

// 재생 커서는 두 시퀀서가 함께 사용하는 60 Hz 표본이다.
void Play_SequenceAudio(Studio& s, const Json& take, int frame);
void Play_EffectAudio(Studio& s, const string& action, int frame);
void Play_EffectAudio(const string& action, const vector<SEQUENCE_SOUND>& sounds, int frame);
void Stop_SequenceAudio();
void Preview_Sound(Studio& s, const string& asset);
void Stop_PreviewSound();
bool Check_SequenceAudio();

NS_END
