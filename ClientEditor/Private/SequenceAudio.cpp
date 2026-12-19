#include "SequenceAudio.h"
#include "Resources.h"
#include "GameInstance.h"
#include "../../Shared/Public/HarborAreas.h"
#include "../../Shared/Public/ParadoxAreas.h"

NS_BEGIN(DnfStudio)

static constexpr double TickMs = Dnf::MillisecondsPerTick;
static constexpr wstring_view PreviewVoice = L"studio/audition";

bool Is_SequenceSound(string_view id)
{
	if (!id.ends_with(".wav"))
	{
		return false;
	}

	for (string_view folder : {"Audio/", "SkillAudio/", "BossAudio/", "EncounterAudio/", "SceneAudio/",
							   "Music/", "Paradox/Vanitas/"})
	{
		if (id.starts_with(folder))
		{
			const auto name = id.substr(folder.size(), id.size() - folder.size() - 4);
			return !name.empty() && name.find_first_not_of(
				"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == string_view::npos;
		}
	}

	return false;
}

// 문서를 바꿀 때마다 원본 파일을 다시 열지 않는다. BuildAssets가 교체하는 인덱스에 시간표도 보관한다.
void Read_SequenceAudio(Studio& s, map<string, string>& labels, map<string, string>& sources)
{
	auto& tracks = s.resourceIndex->soundTracks;
	const auto add = [&](string id, SEQUENCE_SOUND cue, const string& source)
	{
		if (!Is_SequenceSound(cue.asset) || !(cue.startMs >= 0 && cue.startMs < cue.endMs))
		{
			throw runtime_error("시퀀서 음원 연결 오류 " + cue.asset);
		}

		labels.try_emplace(cue.asset, cue.label);
		auto& origin = sources[cue.asset];
		origin += (origin.empty() ? "" : "\n") + id + " · " + source;
		tracks[id].cues.push_back(move(cue));
	};

	for (const string file : {"tracks", "breaker.practice", "weaponmaster.practice", "ghostblade.practice"})
	{
		ifstream input("Resource/SkillAudio/" + file + ".json", ios::binary);
		if (!input)
		{
			continue;
		}
		const auto book = Json::parse(input);
		for (const auto& action : book.at("actions"))
		{
			const string id = action.at("id");
			const auto& events = action.at("events");
			const float gain = .35f / sqrtf(max(1.f, float(events.size()) / 3.f));
			tracks[id].castMs = action.at("ticks").get<double>() * TickMs;
			for (const auto& event : events)
			{
				const string name = event.at("file");
				const double start = event.at("startMs");
				add(id, {"SkillAudio/" + name, name.substr(0, name.size() - 4), start,
						 start + event.at("durationMs").get<double>(), gain}, action.at("replay"));
			}
		}
	}

	for (const string folder : {"BossAudio/", "EncounterAudio/", "Paradox/Vanitas/"})
	{
		ifstream input("Resource/" + folder + "audio.json", ios::binary);
		if (!input)
		{
			continue;
		}
		const auto book = Json::parse(input);
		for (const auto& [key, row] : book.at("tracks").items())
		{
			const string id = row.value("stage", key);
			const string file = row.at("file");
			add(id, {folder + file, file.substr(0, file.size() - 4),
					 row.at("startTick").get<double>() * TickMs, row.at("endTick").get<double>() * TickMs,
					 id.ends_with(".step") ? .18f : .4f}, row.value("source", folder + "audio.json"));
		}
	}

	// 바니타스 원음도 전조와 충격 기준 시각은 동일한 패턴 문서에서 읽는다.
	for (const string id : {"scatter", "front"})
	{
		ifstream input("Resource/Paradox/Vanitas/" + id + ".json", ios::binary);
		if (input)
		{
			tracks["vanitas." + id].castMs = Json::parse(input).at("windupTicks").get<double>() * TickMs;
		}
	}
}

static const SOUND_TRACK* Find_Track(const Studio& s, const string& id)
{
	if (!s.resourceIndex)
	{
		return nullptr;
	}
	const auto& tracks = s.resourceIndex->soundTracks;
	const auto found = tracks.find(id);
	return found == tracks.end() ? nullptr : &found->second;
}

// 실제 시전과 같은 시연용 음원을 먼저 고른다. 원음의 길이는 유지하고 시작 위치만 시전 길이에 맞춘다.
static vector<SEQUENCE_SOUND> Skill_Sounds(const Studio& s, const string& id, double duration)
{
	const bool legacy = id.starts_with("legacy.");
	const auto* track = Find_Track(s, legacy ? id.substr(7) : id);
	if (!legacy && id.find('.') != string::npos)
	{
		string key = id == "breaker.awakening" ? "breaker.ctrl" : id == "breaker.neo" ? "breaker.alt" : id;
		key.insert(key.find('.'), ".practice");
		if (const auto* practice = Find_Track(s, key))
		{
			track = practice;
		}
	}

	if (!track)
	{
		return {};
	}
	auto result = track->cues;
	if (duration > 0 && track->castMs > 0)
	{
		for (auto& cue : result)
		{
			const double length = cue.endMs - cue.startMs;
			cue.startMs *= duration / track->castMs;
			cue.endMs = cue.startMs + length;
		}
	}
	return result;
}

static vector<SEQUENCE_SOUND> Boss_Sounds(const Studio& s, const string& pattern, double start, double hit)
{
	vector<SEQUENCE_SOUND> cues;
	const auto append = [&](const string& role, double at)
	{
		if (const auto* track = Find_Track(s, pattern + role))
		{
			for (auto cue : track->cues)
			{
				cue.startMs += at;
				cue.endMs += at;
				cues.push_back(move(cue));
			}
		}
	};
	if (pattern == "vanitas.scatter")
	{
		append(".prepare", start);
		append(".cast", start);
	}
	append(".telegraph", start);
	append(".impact", hit);
	return cues;
}

static string Venus_Key(const Json& row)
{
	const int gate = row.at("gate");
	const string boss = gate == 1 ? "sereina" : gate == 2 ? "ludis" : "venus" + to_string(row.at("phase").get<int>());
	return boss + "." + row.at("id").get<string>();
}

static vector<SEQUENCE_SOUND> Manual_Sounds(const Json& take)
{
	vector<SEQUENCE_SOUND> cues;
	if (!take.contains("tracks"))
	{
		return cues;
	}

	const float gain = take.value("owner", "").starts_with("boss/") ? .4f : 1.f;
	for (const auto& box : take.at("tracks"))
	{
		if (box.at("kind") == "sound" && Is_SequenceSound(box.at("asset").get_ref<const string&>()))
		{
			cues.push_back({box.at("asset"), box.value("label", ""), box.at("start").get<double>() * TickMs,
							box.at("end").get<double>() * TickMs, gain});
		}
	}
	return cues;
}

// 직접 배치한 박스는 시퀀서에서 편집한다. 이 함수는 게임이 별도로 읽는 원음만 반환한다.
vector<SEQUENCE_SOUND> Sequence_Sounds(const Studio& s, const Json& take)
{
	const string id = take.value("id", "");
	const auto duration = take.value("duration", 0.) * TickMs;
	if (take.contains("venus") || id.starts_with("michaela.") || id.starts_with("raid.") ||
		id.starts_with("harbor.") || id.starts_with("paradox.") || id.starts_with("vanitas."))
	{
		string pattern = id;
		double start{}, hit{};
		if (take.contains("venus"))
		{
			const auto& row = take.at("venus");
			pattern = Venus_Key(row);
			start = row.at("at").get<double>() * TickMs;
			hit = start + row.at("windup").get<double>() * TickMs;
		}
		else if (id.starts_with("raid."))
		{
			// 독립 편집 예제 여섯 개에는 전투 관문 키가 없다. 같은 배우의 전조와 충격을 연결한다.
			static const map<string, string> examples{
				{"raid.sereina_swing", "sereina.tide"}, {"raid.sereina_echo", "sereina.sink"},
				{"raid.ludis_slash", "ludis.tide"}, {"raid.ludis_pulse", "ludis.sink"},
				{"raid.venus_bloom", "venus1.tide"}, {"raid.venus_fall", "venus1.sink"}};
			if (const auto found = examples.find(id); found != examples.end())
			{
				pattern = found->second;
			}
		}
		// 한 번의 시전에서 여러 원이 차례로 떨어져도 발음은 첫 전조와 첫 충격에 맞춘다.
		bool bWarning = false, bImpact = false;
		for (const auto& box : take.at("tracks"))
		{
			const double at = box.at("start").get<double>() * TickMs;
			if (box.value("role", "") == "warning")
			{
				start = bWarning ? min(start, at) : at;
				bWarning = true;
			}
			else if (box.value("role", "") == "impact")
			{
				hit = bImpact ? min(hit, at) : at;
				bImpact = true;
			}
		}
		return Boss_Sounds(s, pattern, start, hit);
	}

	for (const auto& cue : Manual_Sounds(take))
	{
		if (cue.startMs < duration)
		{
			return {};
		}
	}
	return Skill_Sounds(s, id, duration);
}

static vector<SEQUENCE_SOUND> All_Sounds(const Studio& s, const Json& take)
{
	auto cues = Sequence_Sounds(s, take);
	for (auto& cue : Manual_Sounds(take))
	{
		cues.push_back(move(cue));
	}
	return cues;
}

vector<SEQUENCE_SOUND> Effect_Sounds(const Studio& s, const string& action)
{
	if (action.empty())
	{
		return {};
	}

	// 0프레임은 패턴의 전조 시작이다. 시퀀서에서만 존재하는 첫 대기 구간을 빼고 비교한다.
	if (action.starts_with("venus.") && s.game.contains("venusPatterns"))
	{
		for (const auto& row : s.game.at("venusPatterns"))
		{
			if (action == format("venus.{}.{}.{}", row.at("gate").get<int>(), row.at("phase").get<int>(),
								 row.at("id").get<string>()))
			{
				return Boss_Sounds(s, Venus_Key(row), 0, row.at("windup").get<double>() * TickMs);
			}
		}
		return {};
	}
	if (action.starts_with("harbor.") && s.game.contains("harborPatterns"))
	{
		for (const auto& row : s.game.at("harborPatterns"))
		{
			if (row.at("id") == action)
			{
				return Boss_Sounds(s, action, 0, row.at("windup").get<double>() * TickMs);
			}
		}
	}
	if (action.starts_with("vanitas."))
	{
		const auto* track = Find_Track(s, action);
		return track ? Boss_Sounds(s, action, 0, track->castMs) : vector<SEQUENCE_SOUND>{};
	}
	if (action.starts_with("paradox."))
	{
		const auto* pattern = Shared::Find_ParadoxPattern(action);
		return Boss_Sounds(s, action, 0, (pattern ? pattern->windup : 20) * TickMs);
	}

	for (const auto* book : {&s.actions, &s.raidActions})
	{
		if (!book->contains("actions"))
		{
			continue;
		}
		for (const auto& take : book->at("actions"))
		{
			if (take.at("id") != action && take.value("patternId", "") != action)
			{
				continue;
			}
			auto result = All_Sounds(s, take);
			for (const auto& box : take.at("tracks"))
			{
				if (box.value("role", "") == "warning")
				{
					const double start = box.at("start").get<double>() * TickMs;
					for (auto& cue : result)
					{
						cue.startMs -= start;
						cue.endMs -= start;
					}
					break;
				}
			}
			return result;
		}
	}
	return Skill_Sounds(s, action, 0);
}

// 편집기에는 한 시점에 한 재생 커서가 있다. 게임의 발생 ID는 건드리지 않고 원음마다
// 한 번만 발음한다. 같은 파일이라도 서로 다른 타격에 놓인 경우에는 동시 재생한다.
struct AUDIO_CURSOR
{
	string id;
	int lastFrame = -1;
	vector<SEQUENCE_SOUND> cues;
	vector<wstring> voices;

	template <class Stop>
	void Reset(Stop stop)
	{
		for (const auto& key : voices)
		{
			if (!key.empty())
			{
				stop(key);
			}
		}
		voices.clear();
		cues.clear();
		id.clear();
		lastFrame = -1;
	}

	template <class Load, class Play, class Stop>
	void Update(string_view action, int frame, Load load, Play play, Stop stop)
	{
		if (frame < lastFrame || id != action)
		{
			Reset(stop);
		}
		if (frame < 0 || lastFrame == frame)
		{
			return;
		}
		if (lastFrame < 0)
		{
			id = action;
			cues = load();
			voices.resize(cues.size());
		}

		lastFrame = frame;
		const double now = frame * 1000. / EFFECT_PREVIEW_FPS;
		for (size_t i = 0; i < cues.size(); ++i)
		{
			const auto& cue = cues[i];
			if (!voices[i].empty() || now < cue.startMs || now >= cue.endMs)
			{
				continue;
			}
			voices[i] = L"studio/timeline/" + to_wstring(i);
			play(voices[i], cue, now - cue.startMs, cue.endMs - now);
		}
	}
};

static AUDIO_CURSOR audio;

static void Stop_Voice(const wstring& key)
{
	Engine::CGameInstance::Get().Stop_Sound(key);
}

static void Play_Voice(const wstring& key, const SEQUENCE_SOUND& cue, double offset, double duration)
{
	const auto path = fs::path("Resource") / Path_FromUtf8(cue.asset);
	Engine::CGameInstance::Get().Play_Sound(key, path.wstring(), offset, duration, cue.volume);
}

void Play_SequenceAudio(Studio& s, const Json& take, int frame)
{
	audio.Update(take.value("id", ""), frame, [&] { return All_Sounds(s, take); }, Play_Voice, Stop_Voice);
}

void Play_EffectAudio(Studio& s, const string& action, int frame)
{
	audio.Update("effect/" + action, frame, [&] { return Effect_Sounds(s, action); }, Play_Voice, Stop_Voice);
}

void Play_EffectAudio(const string& action, const vector<SEQUENCE_SOUND>& sounds, int frame)
{
	// W → E처럼 두 시전이 이어지면 앞 소리의 꼬리가 다음 소리와 겹치도록 합쳐 놓은 시간표를 쓴다.
	audio.Update("showcase/" + action, frame, [&] { return sounds; }, Play_Voice, Stop_Voice);
}

void Stop_SequenceAudio()
{
	audio.Reset(Stop_Voice);
	Stop_PreviewSound();
}

void Preview_Sound(Studio& s, const string& asset)
{
	Stop_PreviewSound();
	if (!Is_SequenceSound(asset))
	{
		return;
	}
	const auto path = fs::path("Resource") / Path_FromUtf8(asset);
	if (S_OK != Engine::CGameInstance::Get().Play_Sound(PreviewVoice, path.wstring(), 0., 60000., .4f))
	{
		s.status = "음원 또는 오디오 장치를 확인하세요 · " + asset;
	}
}

void Stop_PreviewSound()
{
	Engine::CGameInstance::Get().Stop_Sound(PreviewVoice);
}

bool Check_SequenceAudio()
{
	// 무음 검사에서도 같은 커서로 60 Hz 중복 호출, 중간 진입, 되감기, 정지를 확인한다.
	AUDIO_CURSOR cursor;
	vector<double> offsets;
	set<wstring> live;
	int loads = 0;
	const auto load = [&]()
	{
		++loads;
		return vector<SEQUENCE_SOUND>{{"a", "", 0., 150., 1.f}, {"a", "", 50., 150., 1.f}};
	};
	const auto play = [&](const wstring& key, const SEQUENCE_SOUND&, double offset, double)
	{
		live.insert(key);
		offsets.push_back(offset);
	};
	const auto stop = [&](const wstring& key) { live.erase(key); };
	for (int frame = 0; frame <= 10; ++frame)
	{
		cursor.Update("q", frame, load, play, stop);
		cursor.Update("q", frame, load, play, stop);
	}
	if (loads != 1 || live.size() != 2 || offsets != vector<double>{0., 0.})
	{
		return false;
	}
	cursor.Update("q", 6, load, play, stop);
	cursor.Reset(stop);
	cursor.Update("r", 9, load, play, stop);
	return loads == 3 && live.empty() && offsets == vector<double>{0., 0., 100., 50.};
}

NS_END
