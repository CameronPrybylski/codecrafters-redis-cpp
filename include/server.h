#pragma once

#include <vector>
#include <string>
#include <memory>
#include <functional>
#include <map>
#include <queue>
#include <set>

class StorageEngine;
class MultiManager;

class Server {

public:
    Server(int port = 6379, bool replicant = false);

    int GetPort(){return this->port;}
    void SetArgs(std::map<std::string, std::string>& args){this->args = args;}

    bool Create();
    bool Bind();
    bool ListenForConnections();
    int AcceptClient();



    void Run();
    bool ConnectToMaster();
    bool InitiateHandshake();
    void Close();

    void HandleClient(int client_fd);
    bool ParseNextRespCommand(std::string& stream, std::vector<std::string>& args, size_t& bytesConsumed);
    void HandleMaster();
    void HandleMasterResp(std::string& messageStream);
    void PropagateCommand(int currClient, std::string &commands);
    void PropagateToReplicants(std::string &messageStream, int numOfElements, std::vector<std::string> respArr);
    
    std::string HandleMessageStream(std::string& messageStream, int& numOfElements, std::vector<std::string>& respArr, int client_fd);
    
    int NumberOfElements(std::string& messageStream);
    
    void AddToRespArr(std::string& messageStream, std::vector<std::string>& respArr);

    std::string HandleRespArr(std::vector<std::string>& respArr, int client_fd);
    std::string Echo(std::vector<std::string>& respArr, int client_fd);
    std::string Set(std::vector<std::string>& respArr, int client_fd);
    std::string Get(std::vector<std::string>& respArr, int client_fd);
    std::string RPush(std::vector<std::string>& respArr, int client_fd);
    std::string LPush(std::vector<std::string>& respArr, int client_fd);
    std::string Push(std::vector<std::string>& respArr, bool right);
    std::string LRange(std::vector<std::string>& respArr, int client_fd);
    std::string LLen(std::vector<std::string>& respArr, int client_fd);
    std::string LPop(std::vector<std::string>& respArr, int client_fd);
    std::string RPop(std::vector<std::string>& respArr, int client_fd);
    std::string BLPop(std::vector<std::string>& respArr, int client_fd);
    std::string BRPop(std::vector<std::string>& respArr, int client_fd);

    std::string BPop(std::vector<std::string>& respArr, bool right);
    std::string Pop(std::vector<std::string>& respArr, bool right);

    std::string Type(std::vector<std::string>& respArr, int client_fd);

    std::string XAdd(std::vector<std::string>& respArr, int client_fd);

    std::string XRange(std::vector<std::string>& respArr, int client_fd);
    std::string XRead(std::vector<std::string>& respArr, int client_fd);
    std::string XReadBlock(std::vector<std::string>& respArr);
    std::string ParseRangeEntries(std::map<std::string, std::vector<std::string>>& entriesInRange, std::string streamKey);

    std::string Incr(std::vector<std::string>& respArr, int client_fd);

    std::string Multi(std::vector<std::string>& respArr, int client_fd);
    std::string Exec(std::vector<std::string>& respArr, int client_fd);
    std::string Discard(std::vector<std::string>& respArr, int client_fd);

    std::string Watch(std::vector<std::string>& respArr, int client_fd);
    std::string Unwatch(std::vector<std::string>& respArr, int client_fd);

    std::string Wait(std::vector<std::string>& respArr, int client_fd);

    std::string Info(std::vector<std::string>& respArr, int client_fd);
    std::string Replconf(std::vector<std::string>& respArr, int client_fd);
    std::string Psync(std::vector<std::string>& respArr, int client_fd);

    std::string Config(std::vector<std::string>& respArr, int client_fd);


    void HandleResponse(int client_fd, std::string response);

private:
    int server_fd;
    int master_fd;
    int port;
    bool replicant;
    bool masterHandled;
    int waitCount;
    bool waitCalled;

    std::map<std::string, std::string> args;

    std::set<int> replicants;

    std::shared_ptr<StorageEngine> storageEngine;
    std::shared_ptr<MultiManager> multiManager;

    std::map<std::string, int> clientWatchingKeys;

    std::map<std::string, std::function<std::string(std::vector<std::string>&, int)>> commands;

    std::unordered_map<std::string, std::string> information;
};