#include "ServerFixture.h"
#include "../../Test_Defines.h"

NS_BEGIN(Harness)

int Run_Protocol();

static std::string Utf8(const wchar_t* text)
{
	const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, nullptr, 0, nullptr, nullptr);
	CHECK(count > 1);

	std::string result(count, '\0');
	CHECK(WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, result.data(), count, nullptr, nullptr));
	result.pop_back();

	return result;
}

NS_END

int wmain(int argc, wchar_t** argv)
{
	if (argc < 2)
	{
		return 2;
	}

	const std::wstring_view command = argv[1];

	try
	{
		if (command == L"protocol" && argc == 2)
		{
			return Harness::Run_Protocol();
		}

		const bool studio = command == L"studio-cook" && argc == 11;
		const bool simulation = command == L"server" || command == L"party" || command == L"chat" ||
								command == L"movement" || command == L"market" || command == L"duel" ||
								command == L"character" || command == L"venus" || command == L"harbor";

		if (!studio && (!simulation || (argc != 2 && argc != 4)))
		{
			std::fputs(
				"Harness.exe protocol | server [Server.exe runtime.json] | party [Server.exe runtime.json]\n"
				"Harness.exe chat [Server.exe runtime.json] | market [Server.exe runtime.json]\n"
				"Harness.exe duel [Server.exe runtime.json] | character [Server.exe runtime.json]\n"
				"Harness.exe venus [Server.exe runtime.json] | movement [Server.exe runtime.json]\n"
				"Harness.exe harbor [Server.exe runtime.json]\n"
				"Harness.exe studio-cook Server.exe runtime.json skillEffect pattern telegraph impact radius windup at\n",
				stderr);

			return 2;
		}

		wchar_t executable[32768]{};
		const DWORD length = GetModuleFileNameW(nullptr, executable, 32768);
		CHECK(length > 0 && length < 32768);

		const std::filesystem::path config = std::filesystem::path(executable).parent_path();
		const auto root = config.parent_path().parent_path().parent_path();
		auto binary = root / L"Bin";

		if (config.filename() == L"Debug")
		{
			binary /= L"Debug";
		}

		const auto server = (argc >= 4) ? std::filesystem::absolute(argv[2]) : binary / L"Server.exe";
		const auto file = (argc >= 4) ? std::filesystem::absolute(argv[3]) : root / L"Data" / L"runtime.json";
		CHECK(SetEnvironmentVariableW(L"VOYAGE_LAUNCHER", L"1"));

		WSADATA data{};
		CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);

		int result;

		try
		{
			if (studio)
			{
				const Harness::STUDIO_EXPECTED expected{
					Harness::Utf8(argv[4]),
					Harness::Utf8(argv[5]),
					Harness::Utf8(argv[6]),
					Harness::Utf8(argv[7]),
					std::stod(argv[8]),
					std::stoul(argv[9]),
					std::stoul(argv[10])};

				result = Harness::Run_StudioCook(server, file, expected);
			}
			else if (command == L"movement")
			{
				result = Harness::Run_Movement(server, file);
			}
			else if (command == L"chat")
			{
				result = Harness::Run_Chat(server, file);
			}
			else if (command == L"character")
			{
				result = Harness::Run_Character(server, file);
			}
			else if (command == L"venus")
			{
				result = Harness::Run_Venus(server, file);
			}
			else if (command == L"harbor")
			{
				result = Harness::Run_Harbor(server, file);
			}
			else if (command == L"market")
			{
				result = Harness::Run_Market(server, file);
			}
			else if (command == L"duel")
			{
				result = Harness::Run_Duel(server, file);
			}
			else
			{
				result = command == L"server" ? Harness::Run_Server(server, file) : Harness::Run_Party(server, file);
			}
		}
		catch (...)
		{
			WSACleanup();

			throw;
		}

		WSACleanup();

		return result;
	}
	catch (const std::exception& error)
	{
		std::fprintf(stderr, "Harness: %s\n", error.what());

		return 1;
	}
}
