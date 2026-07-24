#pragma once
#include "NatTraversal.hpp"
#include "Protocol.hpp"
#include "RoutingTable.hpp"
#include "KeyValueStore.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <thread>
#include <atomic>
#include <vector>

#pragma comment(lib, "Ws2_32.lib")

class UdpTransport {
private:
    SOCKET udpSocket = INVALID_SOCKET;
    std::jthread listenThread;           // Фоновый поток C++20
    std::atomic<bool> isRunning{ false };
    RoutingTable& routingTable;
    KeyValueStore& kvStore;
    NatTraversal nat;
    uint16_t activePort = 0; // Запоминаем открытый порт для последующего удаления

    // Фоновая функция чтения из сокета
    void ListenLoop(std::stop_token stopToken) {
        std::vector<uint8_t> recvBuffer(65535); // Буфер максимального размера UDP-пакета
        sockaddr_in clientAddr{};
        int clientAddrLen = sizeof(clientAddr);

        while (!stopToken.stop_requested() && isRunning) {
            int bytesReceived = recvfrom(
                udpSocket,
                reinterpret_cast<char*>(recvBuffer.data()),
                static_cast<int>(recvBuffer.size()),
                0,
                (sockaddr*)&clientAddr,
                &clientAddrLen
            );

            if (bytesReceived == SOCKET_ERROR) {
                int errorCode = WSAGetLastError();
                if (errorCode == WSAEINTR || !isRunning) break;

                // Если данных в сокете пока нет — отдыхаем 10 мс и идем на следующий круг опроса
                if (errorCode == WSAEWOULDBLOCK) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    continue;
                }
                continue;
            }

            if (bytesReceived < sizeof(PacketHeader)) {
                continue; // Игнорируем слишком маленькие пакеты/мусор
            }

            // Обрабатываем пакет, если чтение прошло успешно
            ProcessIncomingPacket(recvBuffer.data(), bytesReceived, clientAddr);
        }
    }

    // Логика разбора входящих байт
    void ProcessIncomingPacket(const uint8_t* buffer, int size, const sockaddr_in& senderAddr) {
        PacketHeader header;
        std::memcpy(&header, buffer, sizeof(PacketHeader));

        // 1. Валидация маркера нашей сети
        if (header.magic != 0x4B) return;

        // Безопасное извлечение IP-адреса отправителя без мусора в буфере
        char ipStr[INET_ADDRSTRLEN] = { 0 };
        inet_ntop(AF_INET, &(senderAddr.sin_addr), ipStr, INET_ADDRSTRLEN);
        uint16_t port = ntohs(senderAddr.sin_port);

        // Формируем структуру контакта отправителя
        NodeInfo senderNode;
        std::memcpy(senderNode.id.bytes.data(), header.senderId.data(), 20);
        senderNode.ipAddress = ipStr;
        senderNode.port = port;

        // По спецификации Kademlia при любом валидном пакете обновляем таблицу
        NodeInfo oldestNodeToPing;
        routingTable.AddNode(senderNode, oldestNodeToPing);

        // Вычисляем указатель на начало полезной нагрузки
        const uint8_t* payload = buffer + sizeof(PacketHeader);
        size_t payloadSize = size - sizeof(PacketHeader);

        // 2. Маршрутизация RPC-команд
        switch (header.type) {
        case MessageType::PING: {
            auto pongPacket = PacketSerializer::SerializeHeader(
                MessageType::PONG,
                header.transactionId,
                routingTable.GetMyId()
            );
            SendRaw(pongPacket.data(), pongPacket.size(), ipStr, port);
            break;
        }
        case MessageType::STORE_REQ: {
            NodeId dataKey;
            std::string dataValue;

            // Десериализуем данные
            if (PacketSerializer::DeserializeStoreRequest(payload, payloadSize, dataKey, dataValue)) {
                // Сохраняем в ключ-значение хранилище
                kvStore.Put(dataKey, dataValue);

                // Отправляем STORE_RES обратно в качестве подтверждения
                auto resPacket = PacketSerializer::SerializeHeader(
                    MessageType::STORE_RES,
                    header.transactionId,
                    routingTable.GetMyId()
                );
                SendRaw(resPacket.data(), resPacket.size(), ipStr, port);
            }
            break;
        }
        case MessageType::FIND_NODE_REQ: {
            if (payloadSize < 20) return;

            NodeId targetId;
            std::memcpy(targetId.bytes.data(), payload, 20);

            auto closestNodes = routingTable.FindClosestNodes(targetId, 20);
            auto resPacket = PacketSerializer::SerializeFindNodeResponse(
                header.transactionId,
                routingTable.GetMyId(),
                closestNodes
            );
            SendRaw(resPacket.data(), resPacket.size(), ipStr, port);
            break;
        }
        case MessageType::FIND_VALUE_REQ: {
            if (payloadSize < 20) return;
            NodeId searchKey;
            std::memcpy(searchKey.bytes.data(), payload, 20);

            std::string foundData;
            bool isFound = kvStore.Get(searchKey, foundData);

            std::vector<NodeInfo> closestNodes;
            if (!isFound) {
                // Если данных у нас нет, ищем ближайшие к ключу узлы
                closestNodes = routingTable.FindClosestNodes(searchKey, 20);
            }

            auto resPacket = PacketSerializer::SerializeFindValueResponse(
                header.transactionId,
                routingTable.GetMyId(),
                isFound,
                foundData,
                closestNodes
            );
            SendRaw(resPacket.data(), resPacket.size(), ipStr, port);
            break;
        }

        default:
            break;
        }
    }

public:
    // Процедура динамического входа в P2P-сеть (Bootstrap)
    // Процедура динамического входа в P2P-сеть (Bootstrap)
    bool BootstrapNode(const std::string& bootstrapIp, uint16_t bootstrapPort) {
        if (!isRunning) return false;

        // Шаг 1: Отправляем тестовый PING, чтобы заявить о себе
        uint32_t txId = 1111;
        auto pingPacket = PacketSerializer::SerializeHeader(MessageType::PING, txId, routingTable.GetMyId());

        bool sent = SendRaw(pingPacket.data(), pingPacket.size(), bootstrapIp, bootstrapPort);
        if (!sent) return false;

        // Даем немного времени сети на обмен сигнальными пакетами
        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        // Шаг 2: Безопасная сборка FIND_NODE через базовый SerializeHeader
        uint32_t txId2 = 2222;
        auto findNodePacket = PacketSerializer::SerializeHeader(MessageType::FIND_NODE_REQ, txId2, routingTable.GetMyId());

        // Вручную дописываем 20 байт своего ID в конец буфера (это и есть тело запроса FIND_NODE)
        NodeId myId = routingTable.GetMyId();
        findNodePacket.insert(findNodePacket.end(), myId.bytes.begin(), myId.bytes.end());

        // Отправляем пакет со всеми 4 аргументами
        return SendRaw(findNodePacket.data(), findNodePacket.size(), bootstrapIp, bootstrapPort);
    }

    UdpTransport(RoutingTable& table, KeyValueStore& store)
        : routingTable(table), kvStore(store) {
    }

    // Инициализация и запуск сетевого сокета
    bool Start(uint16_t port) {
        if (isRunning) return true;

        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) return false;

        udpSocket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (udpSocket == INVALID_SOCKET) {
            WSACleanup();
            return false;
        }

        sockaddr_in serverAddr{};
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_addr.s_addr = INADDR_ANY;
        serverAddr.sin_port = htons(port);

        // Настройка Windows: сначала bind порта
        if (bind(udpSocket, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
            closesocket(udpSocket);
            WSACleanup();
            return false;
        }

        // Настройка Windows: только ПОСЛЕ bind включаем неблокирующий режим
        u_long mode = 1;
        if (ioctlsocket(udpSocket, FIONBIO, &mode) != 0) {
            closesocket(udpSocket);
            WSACleanup();
            return false;
        }

        // Попытка открыть порт на роутере через UPnP NAT Traversal
        std::string nodeName = "Kadelia_Node_" + std::to_string(port);
        if (nat.ForwardPort(port, nodeName)) {
            activePort = port;
        }

        isRunning = true;

        // Безопасный запуск фонового потока через лямбду C++20
        listenThread = std::jthread([this](std::stop_token st) { ListenLoop(st); });

        return true;
    }

    // Низкоуровневая отправка сырых байт по UDP
    bool SendRaw(const uint8_t* data, size_t size, const std::string& targetIp, uint16_t targetPort) {
        if (udpSocket == INVALID_SOCKET || !isRunning) return false;

        sockaddr_in targetAddr{};
        targetAddr.sin_family = AF_INET;
        targetAddr.sin_port = htons(targetPort);
        inet_pton(AF_INET, targetIp.c_str(), &targetAddr.sin_addr);

        int bytesSent = sendto(
            udpSocket,
            reinterpret_cast<const char*>(data),
            static_cast<int>(size),
            0,
            (sockaddr*)&targetAddr,
            sizeof(targetAddr)
        );

        return bytesSent != SOCKET_ERROR;
    }

    // Остановка сетевой службы
    void Stop() {
        if (!isRunning) return;
        isRunning = false;

        if (udpSocket != INVALID_SOCKET) {
            closesocket(udpSocket); // Прерывает блокирующие операции, если они остались
            udpSocket = INVALID_SOCKET;
        }
        WSACleanup();

        if (activePort != 0) {
            nat.RemovePort(activePort);
            activePort = 0;
        }
    }

    ~UdpTransport() { Stop(); }
};
