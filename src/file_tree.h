// file_tree.h — 项目文件树（相对路径 + git 状态徽标）
//
// 与 @ 提及的文件列表区别：那个是扁平路径数组（用于补全），这里返回嵌套结构
// 供侧栏渲染，并且每个节点带 git 状态。两者共用同一套跳过规则与深度上限。
#pragma once

#include <string>
#include <vector>
#include <map>

struct FileTreeNode {
	std::string name;      // 显示名（不含父路径）
	std::string relPath;   // 相对项目根，POSIX 分隔符
	bool isDir = false;
	bool truncated = false; // 因深度/数量上限被截断（目录有更多内容但未展开）
	std::vector<FileTreeNode> children; // 目录专用
	std::string gitStatus; // 两字符 porcelain 状态（" M" / "??" / 空 = 无改动）
};

// 扫描项目目录生成树。maxDepth 相对扫描根计算，0 表示只返回直接子项。
// relDir 非空时按需展开该子目录（相对于 root 的 POSIX 路径），节点仍保留相对 root 的 relPath。
// gitStatusMap 来自 git_util 的 GitStatus()（key 为 POSIX 相对路径）。
std::vector<FileTreeNode> BuildFileTree(const std::wstring& root, int maxDepth,
	const std::map<std::string, std::string>& gitStatusMap,
	const std::string& relDir = "");

// 给顶层节点补上 git 汇总状态：目录取子项里"最严重"的那个状态。
// 用于折叠文件夹时也能看出里面有改动。
void RollupDirStatus(FileTreeNode& node);
