#pragma once
#include <string>

std::string input(const std::string& prompt);
bool confirm(const std::string& prompt);
void menu();

enum class MenuCommand {
    Exit, Create, View, Add, Edit, Delete, Search, Sort, Filter,
    ExportInvalid, ViewInvalid, AnalyzeOwner
};

int readChoice(const std::string& value, int maximum);
