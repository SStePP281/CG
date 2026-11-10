#ifndef PATH_MANAGER_HPP
#define PATH_MANAGER_HPP

#include <iostream>
#include <filesystem>
#include <string>
#include <Windows.h>

namespace PathManager
{
	// Ищем корень ресурсов (папка, в которой лежит Shaders/), поднимаясь вверх от папки exe.
	// Работает и при запуске из x64/Debug в репозитории, и из собранной папки билда, куда скопированы ресурсы.
	inline std::filesystem::path FindRoot()
	{
		wchar_t buffer[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, buffer, MAX_PATH);

		const std::filesystem::path exeDir = std::filesystem::path(buffer).parent_path();

		for (std::filesystem::path dir = exeDir; !dir.empty(); dir = dir.parent_path())
		{
			std::error_code ec;
			if (std::filesystem::is_directory(dir / L"Shaders", ec)) { return dir; }

			if (dir == dir.parent_path()) { break; }
		}

		return exeDir;
	}

	inline const std::filesystem::path& Root()
	{
		static const std::filesystem::path root = FindRoot();
		return root;
	}

	inline std::wstring RootW() { return Root().generic_wstring() + L"/"; }

	// UTF-8, т.к. assimp и PostProcess ожидают UTF-8 строки
	inline std::string RootA() { return Root().generic_u8string() + "/"; }

	inline std::wstring Utf8ToWide(const std::string& s)
	{
		if (s.empty()) { return {}; }

		int size = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
		std::wstring out(size, L'\0');
		MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), size);
		return out;
	}
}

const std::string LOCAL_PATH = PathManager::RootA();
const std::wstring LOCAL_PATH_W = PathManager::RootW();

const std::string POST_PROCESS_FOLDER = "PostProcess/";
const std::wstring POST_PROCESS_FOLDER_W = L"PostProcess/";

const std::string TERRAIN_FOLDER = "Terrain/";
const std::wstring TERRAIN_FOLDER_W = L"Terrain/";

#endif // !PATH_MANAGER_HPP
