#include "Storage.h"
#include <filesystem>
#include <stdexcept>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

const std::string mainFile = "certificates.dat";
const std::string secondFile = "invalid_certificates.dat";
static const std::string magic = "CERT0001";

namespace {
constexpr struct {
    std::string Certificate::*member;
    std::size_t width;
} recordFields[] = {
    {&Certificate::serialNumber, MaxSerialDigits},
    {&Certificate::owner, MaxCertificateTextBytes},
    {&Certificate::issuer, MaxCertificateTextBytes},
    {&Certificate::issueDate, IsoDateBytes},
    {&Certificate::expirationDate, IsoDateBytes},
    {&Certificate::purpose, MaxCertificateTextBytes},
};
}

bool exists(const std::string& path) {
    return std::filesystem::exists(path);
}

Reader::Reader(const std::string& path) : file(path, std::ios::binary) {
    if (!file) throw std::runtime_error("Не удалось открыть файл: " + path);
    char header[8];
    if (!file.read(header, 8) || std::string(header, 8) != magic) throw std::runtime_error("Неверный формат файла: " + path);
}

static std::string readField(std::istream& file, size_t width) {
    std::string field(width, '\0');
    if (!file.read(&field[0], width)) throw std::runtime_error("Неполная запись или ошибка чтения");
    size_t end = field.find('\0');
    if (end != std::string::npos) {
        if (field.find_first_not_of('\0', end) != std::string::npos) throw std::runtime_error("Неверный формат поля");
        field.resize(end);
    }
    return field;
}

bool Reader::next(Certificate& r) {
    if (file.peek() == EOF) {
        if (file.eof() && !file.bad()) return false;
        throw std::runtime_error("Ошибка чтения файла");
    }
    for (const auto& field : recordFields)
        r.*(field.member) = readField(file, field.width);
    int flag = file.get();
    if (flag != 0 && flag != 1) throw std::runtime_error("Неверный признак отзыва в файле");
    r.revoked = flag == 1;
    validate(r);
    return true;
}

Writer::Writer(const std::string& destination) : path(destination), temporary(destination + ".tmp"), file(temporary, std::ios::binary | std::ios::trunc) {
    if (!file) throw std::runtime_error("Не удалось открыть временный файл: " + temporary);
    file.write(magic.data(), magic.size());
    if (!file) {
        file.close();
        std::remove(temporary.c_str());
        throw std::runtime_error("Ошибка записи заголовка");
    }
}

Writer::~Writer() {
    file.close();
    if (!committed) std::remove(temporary.c_str());
}

static void writeField(std::ostream& file, const std::string& value, size_t width) {
    std::string field = value;
    field.resize(width, '\0');
    file.write(field.data(), width);
}

void Writer::put(const Certificate& r) {
    validate(r);
    for (const auto& field : recordFields)
        writeField(file, r.*(field.member), field.width);
    file.put(r.revoked ? 1 : 0);
    if (!file) throw std::runtime_error("Ошибка записи файла");
}

void Writer::commit() {
    // Исходный файл заменяется только после успешной записи и синхронизации временного.
    file.flush();
    file.close();
    if (!file) throw std::runtime_error("Ошибка завершения записи");
    int descriptor = open(temporary.c_str(), O_RDONLY);
    if (descriptor < 0) throw std::runtime_error("Ошибка открытия временного файла для синхронизации");
    int result = fsync(descriptor);
    close(descriptor);
    if (result != 0) throw std::runtime_error("Ошибка синхронизации файла");
    if (std::rename(temporary.c_str(), path.c_str()) != 0) throw std::runtime_error("Не удалось заменить файл: " + path);
    committed = true;
    descriptor = open(".", O_RDONLY | O_DIRECTORY);
    if (descriptor < 0) throw std::runtime_error("Файл заменён, но синхронизация каталога не подтверждена");
    result = fsync(descriptor);
    close(descriptor);
    if (result != 0) throw std::runtime_error("Файл заменён, но синхронизация каталога не подтверждена");
}

void scan(const std::string& path, const std::function<void(const Certificate&)>& action) {
    Reader reader(path);
    Certificate record;
    while (reader.next(record)) action(record);
}
