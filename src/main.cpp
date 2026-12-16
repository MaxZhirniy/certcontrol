#include "Auth.h"
#include "Menu.h"
#include <iostream>
#include <exception>

int main() {
    std::cout << "CertControl — учёт и контроль цифровых сертификатов\n";
    try {
        if (authenticate()) menu();
    } catch (const std::exception& error) {
        std::cerr << "Ошибка: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Работа завершена\n";
    return 0;
}
