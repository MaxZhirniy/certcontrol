#include "Auth.h"
#include "Menu.h"
#include "Storage.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cstdio>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

static const std::string credentialFile = "credentials.dat";
static const int iterations = 600000;

static void derive(const std::string& password, const unsigned char* salt, unsigned char* hash) {
    if (PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()), salt, 16, iterations, EVP_sha256(), 32, hash) != 1) throw std::runtime_error("Ошибка вычисления хеша");
}

static void setup() {
    std::cout << "Первичная настройка учётных данных\n";
    std::string password = input("Пароль (8–128 байт): ");
    if (password.size() < 8 || password.size() > 128) throw std::runtime_error("Недопустимая длина пароля");
    if (password != input("Повторите пароль: ")) throw std::runtime_error("Пароли не совпадают");
    unsigned char salt[16];
    unsigned char hash[32];
    if (RAND_bytes(salt, 16) != 1) throw std::runtime_error("Ошибка генерации соли");
    derive(password, salt, hash);
    int fd = open("credentials.dat.tmp", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd < 0) throw std::runtime_error("Ошибка создания файла учётных данных");
    unsigned char data[56];
    const std::string header = "AUTH0001";
    for (int i = 0; i < 8; ++i) data[i] = header[i];
    for (int i = 0; i < 16; ++i) data[8+i] = salt[i];
    for (int i = 0; i < 32; ++i) data[24+i] = hash[i];
    bool ok = fchmod(fd, 0600) == 0 && write(fd, data, sizeof(data)) == sizeof(data) && fsync(fd) == 0;
    if (close(fd) != 0) ok = false;
    if (!ok || std::rename("credentials.dat.tmp", credentialFile.c_str()) != 0) {
        std::remove("credentials.dat.tmp");
        throw std::runtime_error("Ошибка сохранения учётных данных");
    }
    fd = open(".", O_RDONLY | O_DIRECTORY);
    if (fd < 0) throw std::runtime_error("Ошибка синхронизации каталога");
    int result = fsync(fd);
    close(fd);
    if (result != 0) throw std::runtime_error("Ошибка синхронизации каталога");
    std::cout << "Учётные данные сохранены\n";
}

bool authenticate() {
    if (!exists(credentialFile)) {
        if (exists(mainFile) || exists(secondFile)) throw std::runtime_error("Файл учётных данных отсутствует при существующем реестре");
        setup();
    }
    std::ifstream file(credentialFile, std::ios::binary);
    char header[8];
    unsigned char salt[16];
    unsigned char expected[32];
    if (!file.read(header, 8) || std::string(header, 8) != "AUTH0001" || !file.read(reinterpret_cast<char*>(salt), 16) || !file.read(reinterpret_cast<char*>(expected), 32) || file.peek() != EOF || file.bad()) throw std::runtime_error("Ошибка файла учётных данных");
    while (true) {
        std::string password = input("Введите пароль: ");
        unsigned char hash[32];
        if (password.size() <= 128) {
            derive(password, salt, hash);
            if (CRYPTO_memcmp(hash, expected, 32) == 0) return true;
        }
        std::cout << "Неверные учётные данные\n";
        if (!confirm("Повторить вход?")) return false;
    }
}
