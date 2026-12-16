#pragma once
#include "Certificate.h"
#include <string>

void createFile();
void view(const std::string& path);
void addRecord();
void editRecord();
void deleteRecord();
void searchRecords();
void sortRecords();
void filterRecords();
void exportInvalid();
void analyzeOwner();
