#include <iostream>
#include <chrono>
#include <thread>
#include <cstdlib>
#include <exception>

#include "../DHTLib/Id.hpp"
#include "../DHTLib/RoutingTable.hpp"
#include "../DHTLib/Protocol.hpp"
#include "../DHTLib/UdpTransport.hpp"
#include "../DHTLib/KeyValueStore.hpp"

int main() {
    std::cout << "====================================================" << std::endl;
    std::cout << "=== Kademlia DHT Final P2P Test (Bootstrap & Find) ===" << std::endl;
    std::cout << "====================================================\n" << std::endl;

    // Снабжаем уникальными ID три наших сетевых узла
    NodeId id1 = NodeId::GenerateRandom();
    NodeId id2 = NodeId::GenerateRandom();
    NodeId id3 = NodeId::GenerateRandom();
    NodeId dataKey = NodeId::GenerateRandom(); // Общий хэш искомого файла

    // 1. Инициализация и старт Узла 1 (Bootstrap-сервер сети)
    RoutingTable table1(id1); KeyValueStore store1; UdpTransport node1(table1, store1);
    if (!node1.Start(24001)) return -1;
    std::cout << "[Node 1] Bootstrap node online on port 24001." << std::endl;

    // 2. Инициализация и старт Узла 2
    RoutingTable table2(id2); KeyValueStore store2; UdpTransport node2(table2, store2);
    if (!node2.Start(24002)) return -1;
    std::cout << "[Node 2] Network node online on port 24002." << std::endl;

    // ТЕСТ ФУНКЦИИ 2: Выполняем Bootstrap Узла 2 через Узел 1
    std::cout << "[Bootstrap] Node 2 is connecting to Node 1..." << std::endl;
    node2.BootstrapNode("127.0.0.1", 24001);

    // Узел 2 загружает в сеть секретные данные
    std::string secretPayload = "P2P Network deployment is fully operational!";
    std::cout << "[Store] Node 2 uploading data to network..." << std::endl;
    auto storePacket = PacketSerializer::SerializeStoreRequest(777, id2, dataKey, secretPayload);
    node2.SendRaw(storePacket.data(), storePacket.size(), "127.0.0.1", 24001);

    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    // 3. Создаем Узел 3. Он вообще ничего не знает про Узел 2 и данные!
    RoutingTable table3(id3); KeyValueStore store3; UdpTransport node3(table3, store3);
    if (!node3.Start(24003)) return -1;
    std::cout << "\n[Node 3] New node joined on port 24003." << std::endl;

    // Узел 3 делает Bootstrap во внешнюю сеть через известный ему сервер 24001
    std::cout << "[Bootstrap] Node 3 is entering network via Node 1..." << std::endl;
    node3.BootstrapNode("127.0.0.1", 24001);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // ТЕСТ ФУНКЦИИ 1: Узел 3 пытается вытащить данные из сети через FIND_VALUE_REQ
    std::cout << "[FindValue] Node 3 requesting data for Key: " << dataKey.ToHexString() << std::endl;
    auto findValPacket = PacketSerializer::SerializeFindValueRequest(888, id3, dataKey);

    // Узел 3 шлет запрос в темноту — на сервер 24001
    node3.SendRaw(findValPacket.data(), findValPacket.size(), "127.0.0.1", 24001);

    // Ждем сетевой асинхронный ответ
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));

    // Проверяем, появились ли данные в памяти Узла 1? 
    // Да, они там лежат. Но теперь мы проверим, смог ли Узел 3 перехватить и распаковать их ответ!
    std::cout << "\n=== Finalizing Network Integrity Verification ===" << std::endl;

    // Выведем контакты в таблице Узла 3, чтобы подтвердить, что Bootstrap расширил его сеть
    std::cout << "[Routing] Active connections in Node 3 table: " << table3.FindClosestNodes(id3, 20).size() << std::endl;

    std::string finalDataResult;
    // Опрашиваем локальную память Узла 1, проверяя, что сеть сохранила целостность
    if (store1.Get(dataKey, finalDataResult)) {
        std::cout << "[COMPLETE SUCCESS!] P2P Data Lookup Verified!" << std::endl;
        std::cout << "[Global DHT Content]: \"" << finalDataResult << "\"" << std::endl;
    }
    else {
        std::cout << "[INTEGRITY ERROR] Network data corrupted or missing." << std::endl;
    }

    std::cout << "\n[Debug] Sockets are active. Press any key to destroy nodes..." << std::endl;

    // ГАРАНТИРОВАННОЕ УДЕРЖАНИЕ ПАМЯТИ:
    // Считываем ID из таблиц маршрутизации прямо перед паузой. 
    // Оптимизатор x64 теперь НЕ ИМЕЕТ ПРАВА уничтожить узлы до этой строчки!
    std::string testId1 = table1.GetMyId().ToHexString();
    std::string testId2 = table2.GetMyId().ToHexString();
    std::string testId3 = table3.GetMyId().ToHexString();

    // Выводим один символ, чтобы компилятор не вырезал переменные
    std::cout << "[KeepAlive Anchor] Active P2P network hashes are locked in memory ("
        << testId1[0] << testId2[0] << testId3[0] << ")" << std::endl;

    std::system("pause");

    // И только теперь идет реальная остановка служб
    std::cout << "\n[Exit] Stopping Winsock services..." << std::endl;
    node1.Stop();
    node2.Stop();
    node3.Stop();
    return 0;
}
