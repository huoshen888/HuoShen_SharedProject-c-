// windows.h 必须在 INIConfig.h 之前包含：该头文件里有 using namespace std，
// 之后再把 Win 头里的 byte 拉进来会与 std::byte 冲突
#include <windows.h>

#include "INIConfig.h"
#include "utils.h"
#include <algorithm>
#include <fstream>
#include <string>
#include <iostream>
#include <string.h>
#include <utility>
#include <vector>

namespace {

// 打开输入流：优先用 UTF-16 路径（宽版/UTF-8 窄版都能正确打开中文路径），
// 打不开再退回原始窄路径，兼容历史上按 ANSI 传进来的旧调用。
bool OpenInput(std::ifstream& f, const std::string& path)
{
    const std::wstring wpath = utils::Utf8ToUtf16(path);
    f.clear();
    if (!wpath.empty()) {
        f.open(wpath.c_str());
        if (f.is_open()) {
            return true;
        }
        f.clear();
    }
    f.open(path.c_str());
    return f.is_open();
}

// 打开输出流，语义同 OpenInput
bool OpenOutput(std::ofstream& f, const std::string& path)
{
    const std::wstring wpath = utils::Utf8ToUtf16(path);
    f.clear();
    if (!wpath.empty()) {
        f.open(wpath.c_str());
        if (f.is_open()) {
            return true;
        }
        f.clear();
    }
    f.open(path.c_str());
    return f.is_open();
}

} // namespace

// 构造函数只保存一份 UTF-8 路径，宽路径在打开文件时按需解码，
// 这样类里不会多出成员，和调用方可能残留的旧头文件布局保持一致。
INIConfig::INIConfig(string _path)
    : project(new map<string, object>()), path(_path)
{
}

INIConfig::INIConfig(const std::wstring& _path)
    : project(new map<string, object>()), path(utils::Utf16ToUtf8(_path))
{
}

// 拷贝：深拷贝一份配置表，避免两个对象持有同一个指针
INIConfig::INIConfig(const INIConfig& other)
    : project(other.project != nullptr ? new map<string, object>(*other.project) : nullptr),
      path(other.path)
{
}

// 拷贝赋值：先分配成功再释放旧资源，保证异常安全
INIConfig& INIConfig::operator=(const INIConfig& other)
{
    if (this != &other) {
        map<string, object>* copy =
            other.project != nullptr ? new map<string, object>(*other.project) : nullptr;
        delete project;
        project = copy;
        path = other.path;
    }
    return *this;
}

// 移动：直接接管指针，并把源对象置空，保证析构时不会重复 delete
INIConfig::INIConfig(INIConfig&& other) noexcept
    : project(other.project), path(std::move(other.path))
{
    other.project = nullptr;
}

INIConfig& INIConfig::operator=(INIConfig&& other) noexcept
{
    if (this != &other) {
        delete project;
        project = other.project;
        path = std::move(other.path);
        other.project = nullptr;
    }
    return *this;
}

INIConfig::~INIConfig()
{
    delete project;
    project = nullptr;
}

bool INIConfig::ReadINI()
{
    string line;
    string type;
    int i;

    // 尝试打开文件
    ifstream f;
    bool opened = OpenInput(f, path);

    // 如果文件不存在，则创建空文件
    if (!opened) {
        ofstream createFile;
        if (!OpenOutput(createFile, path)) {
            return false; // 创建文件失败
        }
        createFile.close();

        // 重新尝试打开
        opened = OpenInput(f, path);
        if (!opened) {
            return false; // 再次打开失败
        }
    }

    // 清空现有配置
    project->clear();

    // 读取文件内容
    while (getline(f, line)) {
        // 清理旧版本可能残留的内嵌 '\0' 字符，兼容历史配置文件
        line.erase(std::remove(line.begin(), line.end(), '\0'), line.end());

        // 跳过注释和空行
        if (line.substr(0, 1) == "#" || line.empty()) {
            continue;
        }

        // 处理节(section)
        if (line.substr(0, 1) == "[") {
            type = line.substr(1, line.length() - 2);
            continue;
        }

        // 如果没有节定义，跳过
        if (type.empty()) {
            continue;
        }

        // 解析键值对
        i = static_cast<int>(line.find("="));
        if (i == -1) {
            continue; // 无效行
        }

        // 如果节不存在，创建新节
        if (project->find(type) == project->end()) {
            object obj;
            (*project)[type] = std::move(obj);
        }

        // 添加键值对
        object& obj = (*project)[type]; // 使用引用避免不必要的拷贝
        obj[line.substr(0, i)] = line.substr(i + 1); // 从等号后开始截取到行尾
    }

    f.close();
    return true;
}

void INIConfig::ShowINI()
{
    map<string, object>::iterator it;
    for(it = project->begin(); it != project->end(); it++)
    {
        cout << "[" << (*it).first << "]" << endl;
        object obj = (*it).second;
        map<string, string>::iterator iv;
        for(iv=obj.begin(); iv!=obj.end(); iv++)
        {
            cout << (*iv).first << "=" << (*iv).second << endl;
        }
    }
}

void INIConfig::Clear()
{
    // 原来的写法一边遍历一边 erase，迭代器失效后继续 ++ 属于未定义行为，
    // 会破坏 map 内部结构，最终在析构时表现为堆损坏崩溃；
    // 直接 clear 语义相同且安全。
    if (project != nullptr) {
        project->clear();
    }
}

string INIConfig::GetConfig(string _project, string _object, string _default)
{
    if (project->find(_project) == project->end())
    {
        return _default;
    }
    object obj = (*project)[_project];
    if (obj.find(_object) == obj.end())
    {
        return _default;
    }
    return obj[_object];
}

vector<string> INIConfig::GetProject(string _project)
{
    vector<string> list;
    map<string, object>::iterator it;
    for(it = project->begin(); it != project->end(); it++)
    {
        if((*it).first == _project)
        {
            object obj = (*it).second;
            map<string, string>::iterator iv;
            for(iv = obj.begin(); iv != obj.end(); iv++)
            {
                list.push_back((*iv).first);
            }
        }
    }
    return std::move(list);
}

void INIConfig::Append(string _project, string _object, string _value)
{
    if(project->find(_project) == project->end())
    {
        object obj;
        (*project)[_project] = std::move(obj);
    }
    object obj = (*project)[_project];
    obj[_object] = _value;
    (*project)[_project] = std::move(obj);
}

void INIConfig::RemoveSection(string _project)
{
    project->erase(_project);
}

bool INIConfig::WriteINI()
{
    string data;
    ofstream f;
    if (!OpenOutput(f, path)) {
        return false;
    }
    map<string, object>::iterator it;
    for(it = project->begin(); it!=project->end(); it++)
    {
        data.append("[");
        data.append((*it).first);
        data.append("]");
        data.append("\n");
        object obj = (*it).second;
        map<string, string>::iterator iv;
        for(iv=obj.begin(); iv!=obj.end(); iv++)
        {
            data.append((*iv).first);
            data.append("=");
            data.append((*iv).second);
            data.append("\n");
        }
    }
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
    f.flush();
    f.close();
    return true;
}

vector<string> INIConfig::GetAllSections()
{
    vector<string> list;
    map<string, object>::iterator it;
    for (it = project->begin(); it != project->end(); it++)
    {
        list.push_back((*it).first);
    }
    return list;
}