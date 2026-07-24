#pragma once
#include <windows.h>
#include <natupnp.h>
#include <comutil.h>
#include <iostream>
#include <string>

// Автоматическая линковка необходимых системных библиотек Windows
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

class NatTraversal {
private:
    IUPnPNAT* pUPnPNAT = nullptr;
    IStaticPortMappingCollection* pPortMappings = nullptr;
    bool comInitialized = false;

public:
    NatTraversal() {
        // 1. Инициализируем многопоточную подсистему COM (Component Object Model) Windows
        HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
        if (SUCCEEDED(hr)) {
            comInitialized = true;
        }
    }

    // Метод для автоматического проброса UDP порта на роутере
    /*bool ForwardPort(uint16_t port, const std::string& description) {
        if (!comInitialized) return false;

        // 2. Создаем экземпляр системного COM-объекта UPnPNAT
        HRESULT hr = CoCreateInstance(
            CLSID_UPnPNAT,
            NULL,
            CLSCTX_INPROC_SERVER,
            IID_IUPnPNAT,
            reinterpret_cast<void**>(&pUPnPNAT)
        );

        if (FAILED(hr) || !pUPnPNAT) {
            return false;
        }

        // 3. Получаем коллекцию существующих статических маппингов портов роутера
        hr = pUPnPNAT->get_StaticPortMappingCollection(&pPortMappings);
        if (FAILED(hr) || !pPortMappings) {
            // Если вернулась ошибка, значит роутер в локальной сети не поддерживает UPnP или он отключен
            pUPnPNAT->Release();
            pUPnPNAT = nullptr;
            return false;
        }

        // Подготавливаем параметры для передачи в COM-интерфейс (требуется тип BSTR и VARIANT)
        BSTR bstrProtocol = SysAllocString(L"UDP");
        BSTR bstrDescription = SysAllocString(L"Kadelia P2P Node");

        // В UPnP для указания локального компьютера сети можно передать пустую строку, 
        // и роутер сам определит IP-адрес отправителя запроса
        BSTR bstrLocalClient = SysAllocString(L"192.168.0.183");

        IStaticPortMapping* pNewMapping = nullptr;

        // 4. Вызываем метод добавления проброса порта на роутере
        hr = pPortMappings->Add(
            port,               // Внешний порт на роутере
            bstrProtocol,       // Протокол (UDP)
            port,               // Внутренний порт на вашем компьютере
            bstrLocalClient,    // Внутренний IP-клиент (автоопределение)
            VARIANT_TRUE,       // Включить правило прямо сейчас
            bstrDescription,    // Описание правила в панели роутера
            &pNewMapping        // Указатель на созданный объект правила
        );

        // Освобождаем выделенные под строки ресурсы BSTR
        SysFreeString(bstrProtocol);
        SysFreeString(bstrDescription);
        SysFreeString(bstrLocalClient);

        if (SUCCEEDED(hr)) {
            if (pNewMapping) pNewMapping->Release();
            return true;
        }

        // Если порт уже был проброшен ранее, Add вернет ошибку, но порт останется открытым
        return hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
    }*/

    bool ForwardPort(uint16_t port, const std::string& description) {
        if (!comInitialized) {
            std::cout << "[UPnP Debug] COM not initialized!" << std::endl;
            return false;
        }

        HRESULT hr = CoCreateInstance(
            CLSID_UPnPNAT, NULL, CLSCTX_INPROC_SERVER,
            IID_IUPnPNAT, reinterpret_cast<void**>(&pUPnPNAT)
        );

        if (FAILED(hr) || !pUPnPNAT) {
            std::cout << "[UPnP Debug] CoCreateInstance failed with code: " << std::hex << hr << std::endl;
            return false;
        }

        hr = pUPnPNAT->get_StaticPortMappingCollection(&pPortMappings);
        if (FAILED(hr) || !pPortMappings) {
            std::cout << "[UPnP Debug] get_StaticPortMappingCollection failed (Router UPnP disabled) Code: " << std::hex << hr << std::endl;
            if (pUPnPNAT) pUPnPNAT->Release();
            pUPnPNAT = nullptr;
            return false;
        }

        BSTR bstrProtocol = SysAllocString(L"UDP");
        std::wstring wdesc(description.begin(), description.end());
        BSTR bstrDescription = SysAllocString(wdesc.c_str());
        BSTR bstrLocalClient = SysAllocString(L"192.168.0.183"); // Ваш IP устройства

        IStaticPortMapping* pNewMapping = nullptr;

        hr = pPortMappings->Add(
            port, bstrProtocol, port, bstrLocalClient,
            VARIANT_TRUE, bstrDescription, &pNewMapping
        );

        SysFreeString(bstrProtocol);
        SysFreeString(bstrDescription);
        SysFreeString(bstrLocalClient);

        // ВЫВОДИМ СТАТУС ВЗАИМОДЕЙСТВИЯ С РОУТЕРОМ
        if (SUCCEEDED(hr)) {
            std::cout << "[UPnP Debug] Port " << port << " successfully opened on Router!" << std::endl;
            if (pNewMapping) pNewMapping->Release();
            return true;
        }

        std::cout << "[UPnP Debug] Router rejected port " << port << ". Code: " << std::hex << hr << std::endl;
        return hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
    }

    // Метод для удаления правила проброса при закрытии узла (чтобы не оставлять дыр в роутере)
    void RemovePort(uint16_t port) {
        if (pPortMappings) {
            BSTR bstrProtocol = SysAllocString(L"UDP");
            pPortMappings->Remove(port, bstrProtocol);
            SysFreeString(bstrProtocol);
        }
    }

    ~NatTraversal() {
        // Корректно освобождаем все COM-интерфейсы
        if (pPortMappings) {
            pPortMappings->Release();
            pPortMappings = nullptr;
        }
        if (pUPnPNAT) {
            pUPnPNAT->Release();
            pUPnPNAT = nullptr;
        }
        if (comInitialized) {
            CoUninitialize();
        }
    }
};
