#pragma once
#include "Certificate.h"
#include <fstream>
#include <functional>

extern const std::string mainFile;
extern const std::string secondFile;

class Reader {
    std::ifstream file;
public:
    explicit Reader(const std::string& path);
    bool next(Certificate& record);
};

class Writer {
    std::string path;
    std::string temporary;
    std::ofstream file;
    bool committed = false;
public:
    explicit Writer(const std::string& destination);
    ~Writer();
    void put(const Certificate& record);
    void commit();
};

bool exists(const std::string& path);
void scan(const std::string& path, const std::function<void(const Certificate&)>& action);
