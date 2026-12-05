#include <server.h>
#include <storage_engine.h>
#include <multi.h>

#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <thread>
#include <algorithm>
#include <cstdint>


Server::Server(int port, bool replicant) : port(port), replicant(replicant), master_fd(-1), masterHandled(false), waitCount(0), waitCalled(false)
{
    storageEngine = std::make_shared<StorageEngine>();
    multiManager = std::make_shared<MultiManager>();

    commands["ECHO"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Echo(respArr, client_fd); };
    commands["SET"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Set(respArr, client_fd); };
    commands["GET"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Get(respArr, client_fd); };
    commands["RPUSH"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->RPush(respArr, client_fd); };
    commands["LPUSH"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->LPush(respArr, client_fd); };
    commands["LRANGE"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->LRange(respArr, client_fd); };
    commands["LLEN"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->LLen(respArr, client_fd); };
    commands["LPOP"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->LPop(respArr, client_fd); };
    commands["BLPOP"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->BLPop(respArr, client_fd); };
    commands["TYPE"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Type(respArr, client_fd); };
    commands["XADD"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->XAdd(respArr, client_fd); };
    commands["XRANGE"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->XRange(respArr, client_fd); };
    commands["XREAD"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->XRead(respArr, client_fd); };

    commands["INCR"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Incr(respArr, client_fd); };

    commands["EXEC"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Exec(respArr, client_fd); };
    commands["DISCARD"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Discard(respArr, client_fd); };
    commands["WATCH"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Watch(respArr, client_fd); };
    commands["UNWATCH"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Unwatch(respArr, client_fd); };

    commands["INFO"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Info(respArr, client_fd); };
    commands["REPLCONF"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Replconf(respArr, client_fd); };
    commands["PSYNC"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Psync(respArr, client_fd); };
    
    commands["WAIT"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Wait(respArr, client_fd); };
    commands["CONFIG"] = [this](std::vector<std::string>& respArr, int client_fd) { return this->Config(respArr, client_fd); };
}

bool Server::Create()
{
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if(server_fd < 0)
    {
        return false;
    }
    int reuse = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        std::cerr << "setsockopt failed\n";
        return false;
    }
    return true;
}

bool Server::Bind()
{
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(this->port);

    if (bind(server_fd, (struct sockaddr *) &server_addr, sizeof(server_addr)) != 0) {
        std::cerr << "Failed to bind to port 6379\n";
        return false;
    }

    return true;
}

bool Server::ListenForConnections()
{
    int connection_backlog = 5;
    if (listen(server_fd, connection_backlog) != 0) {
        std::cerr << "listen failed\n";
        return false;
    }
    return true;
}

int Server::AcceptClient()
{
  /*
  struct sockaddr_in client_addr;
  int client_addr_len = sizeof(client_addr);
  std::cout << "Waiting for a client to connect...\n";

  // You can use print statements as follows for debugging, they'll be visible when running tests.
  std::cout << "Logs from your program will appear here!\n";

  // Uncomment the code below to pass the first stage
  int client = accept(server_fd, (struct sockaddr *) &client_addr, (socklen_t *) &client_addr_len);
  */
  int client = accept(server_fd, nullptr, nullptr);
  return client;
}

void Server::Run()
{
    if(!(Create() && Bind() && ListenForConnections()))
    {
        return;
    }
    if(replicant)
    {
        if(!(ConnectToMaster() && InitiateHandshake()))
        {
            return;
        }
    }
    if(master_fd > 0)
        std::thread(&Server::HandleMaster, this).detach();
    while(true)
    {
        int client = AcceptClient();
        if(client > -1)
        {
            if(replicant)
            {
                this->replicants.insert(client);
            }
            std::thread(&Server::HandleClient, this, client).detach();
        }
    }
}

bool Server::ConnectToMaster()
{
    if(port != 6379)
    {
        std::string host = "localhost";
        std::string port = "6379";

        struct addrinfo hints{}, *res;
        hints.ai_family = AF_INET;       // IPv4
        hints.ai_socktype = SOCK_STREAM; // TCP

        // Resolve "localhost" and "6379" into a socket address
        if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0) {
            std::cerr << "Failed to resolve master address\n";
            return false;
        }

        // 1. Create a new socket file descriptor
        int master_fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (master_fd < 0) {
            std::cerr << "Failed to create socket\n";
            freeaddrinfo(res);
            return false;
        }

        // 2. Connect the socket to the master
        if (connect(master_fd, res->ai_addr, res->ai_addrlen) < 0) {
            std::cerr << "Failed to connect to master\n";
            close(master_fd);
            freeaddrinfo(res);
            return false;
        }

        freeaddrinfo(res);
        // Keep this fd open for the rest of the handshake
        this->master_fd = master_fd;
        
        return true;
    }
    return false;
}

bool Server::InitiateHandshake()
{
    std::string ping = "*1\r\n$4\r\nPING\r\n";    
    std::string listeningPort = "*3\r\n$8\r\nREPLCONF\r\n$14\r\nlistening-port\r\n$4\r\n" + std::to_string(this->port) + "\r\n";
    std::string capa = "*3\r\n$8\r\nREPLCONF\r\n$4\r\ncapa\r\n$6\r\npsync2\r\n";
    std::string psync = "*3\r\n$5\r\nPSYNC\r\n$1\r\n?\r\n$2\r\n-1\r\n";
    
    std::vector<std::string> replconf = {ping, listeningPort, capa, psync};
    std::string messageStream = "";
    for(int i = 0; i < replconf.size(); ++i)
    {
        HandleResponse(master_fd, replconf[i]);
        HandleMasterResp(messageStream);
        messageStream = "";
    }
    HandleMasterResp(messageStream);
    messageStream = "";
    return true;
}

void Server::Close()
{
    close(server_fd);
}

void Server::HandleClient(int client_fd)
{
  std::string messageStream;
  std::vector<std::string> respArr;
  int numOfElements = 0;
  while(true)
  {
    char buffer[64] = {};
    ssize_t bytesReceived = recv(client_fd, buffer, sizeof(buffer) - 1, 0);
    if(bytesReceived <= 0)
    {
      break;
    }
    std::string msg(buffer);
    messageStream += msg;
    if(messageStream.find("SET") != std::string::npos)
    {
        PropagateCommand(client_fd, messageStream);
    }
    if(messageStream.find("WAIT") != std::string::npos)
    {
        std::string replconf = "*3\r\n$8\r\nREPLCONF\r\n$6\r\nGETACK\r\n$1\r\n*\r\n";
        PropagateCommand(client_fd, replconf);
    }
    std::string response = HandleMessageStream(messageStream, numOfElements, respArr, client_fd);
    if(!response.empty())
    {
        if(replicants.contains(client_fd) && response == "+OK\r\n")
        {
            waitCount += 1;
            continue;
        }
        HandleResponse(client_fd, response);  
    }
  }
  close(client_fd);
}

// Helper: Parses ONE complete RESP array command from the start of `stream`.
// Returns true if a full command was parsed, populating `args` and `bytesConsumed`.
bool Server::ParseNextRespCommand(std::string& stream, std::vector<std::string>& args, size_t& bytesConsumed)
{
    args.clear();
    bytesConsumed = 0;
    size_t star = stream.find("*");
    if(star != std::string::npos)
    {
        stream = stream.substr(star, stream.length());
    }

    if (stream.empty() || stream[0] != '*') {
        return false;
    }

    size_t pos = 1;
    size_t lineEnd = stream.find("\r\n", pos);
    if (lineEnd == std::string::npos) {
        return false; // Incomplete header
    }

    int numElements = std::stoi(stream.substr(pos, lineEnd - pos));
    pos = lineEnd + 2;

    for (int i = 0; i < numElements; ++i) {
        if (pos >= stream.size() || stream[pos] != '$') {
            return false;
        }
        pos += 1; // Skip '$'

        lineEnd = stream.find("\r\n", pos);
        if (lineEnd == std::string::npos) {
            return false; // Incomplete bulk string length
        }

        int strLen = std::stoi(stream.substr(pos, lineEnd - pos));
        pos = lineEnd + 2;

        // Check if full payload + trailing \r\n has arrived
        if (pos + strLen + 2 > stream.size()) {
            return false; // Wait for more bytes from recv()
        }

        args.push_back(stream.substr(pos, strLen));
        pos += strLen + 2; // Advance past payload and \r\n
    }

    bytesConsumed = pos;
    return true;
}

void Server::HandleMaster()
{
    std::string messageStream;
    size_t offset = 0; // Tracks exact bytes of commands processed so far

    while (true)
    {
        char buffer[1024] = {};
        ssize_t bytesReceived = recv(master_fd, buffer, sizeof(buffer) - 1, 0);
        if (bytesReceived <= 0)
        {
            break;
        }

        // Append exact bytes received (do not rely on null-termination)
        messageStream.append(buffer, bytesReceived);

        // Drain all complete commands currently sitting in messageStream
        std::vector<std::string> args;
        size_t bytesConsumed = 0;

        while (ParseNextRespCommand(messageStream, args, bytesConsumed))
        {
            if (!args.empty())
            {
                std::string cmd = args[0];
                // Normalize command name to uppercase for safe comparison
                for (char& c : cmd) c = std::toupper(c);

                if (cmd == "REPLCONF" && args.size() >= 3)
                {
                    std::string subcmd = args[1];
                    for (char& c : subcmd) c = std::toupper(c);

                    if (subcmd == "GETACK")
                    {
                        // Reply with current offset BEFORE adding GETACK's own bytes
                        std::string offsetStr = std::to_string(offset);
                        std::string reply = "*3\r\n$8\r\nREPLCONF\r\n$3\r\nACK\r\n$" +
                                            std::to_string(offsetStr.size()) + "\r\n" +
                                            offsetStr + "\r\n";
                        HandleResponse(master_fd, reply);
                    }
                }
                else if (cmd == "SET")
                {
                    // Extract the exact raw command slice to pass to your existing handler
                    std::string rawCmd = messageStream.substr(0, bytesConsumed);
                    int numOfElements = static_cast<int>(args.size());
                    PropagateToReplicants(rawCmd, numOfElements, args);
                }
                // PING and other propagated commands require no response, just byte counting
            }

            // Add the exact byte length of this command and remove it from the buffer
            offset += bytesConsumed;
            messageStream.erase(0, bytesConsumed);
        }
    }

    close(master_fd);
}
/*
void Server::HandleMaster()
{
    std::string messageStream;
    std::vector<std::string> respArr;
    int numOfElements = 0;
    int size = 0;
    std::string sendMessage = "*3\r\n$8\r\nREPLCONF\r\n$3\r\nACK\r\n";
    while(true)
    {
        char buffer[256] = {};
        ssize_t bytesReceived = recv(master_fd, buffer, sizeof(buffer) - 1, 0);
        if(bytesReceived <= 0)
        {
            break;
        }
        std::string msg(buffer);
        messageStream += msg;
        if(messageStream.find("SET") != std::string::npos)
        {
            size_t start = messageStream.find("*");
            if(start != std::string::npos)
            {
                while(start != std::string::npos)
                {
                    messageStream = messageStream.substr(start + 1, messageStream.length());
                    size_t end = messageStream.find("*");
                    std::string chunk = messageStream.substr(0, end);
                    chunk = "*" + chunk;
                    PropagateToReplicants(chunk, numOfElements, respArr);
                    start = messageStream.find("*");
                }
            }
        }
        else if(messageStream.find("GETACK") != std::string::npos)
        {
            sendMessage = "*3\r\n$8\r\nREPLCONF\r\n$3\r\nACK\r\n";
            if(size == 0)
            {
                sendMessage += "$" + std::to_string(1) + "\r\n";
                sendMessage += std::to_string(size) + "\r\n";
                HandleResponse(master_fd, sendMessage);
            }
            else
            {
                int digits = 0;
                int sizeD = size;
                while(sizeD > 0)
                {
                    digits += 1;
                    sizeD /= 10;
                }
                if(size == 0)
                {
                    digits = 1;
                }
                sendMessage += "$" + std::to_string(digits) + "\r\n";
                sendMessage += std::to_string(size) + "\r\n";
                HandleResponse(master_fd, sendMessage);
            }
            //messageStream = sendMessage;
            //size += messageStream.size();
            std::cout << "Size: " << size << "\n";
        }
        else if(messageStream.find("REPLCONF ACK") != std::string::npos)
        {
            continue;
        }
        //
        size += messageStream.size() - 6;
        size_t star = messageStream.find("*");
        if(star != std::string::npos)
        {
            messageStream = messageStream.substr(star + 1, messageStream.length());
            star = messageStream.find("*");
            messageStream = messageStream.substr(0, star);
        }
        
        //std::string ping = "*1\r\n$4\r\nPING\r\n";
        //std::cout << "Size of ping" << ping.size() << "\n";
        std::cout << "Message Stream " << messageStream << " Message Stream Size: " << messageStream.size() << "\n";
    }
    close(master_fd);
}
*/
//*3rn$8rnREPLCONFrn$3rnACKrn$2rn34rn
//*1\r\n$4\r\nPING\r\n
void Server::HandleMasterResp(std::string& messageStream)
{
    char buffer[88] = {};
    ssize_t bytesReceived = recv(master_fd, buffer, sizeof(buffer) - 1, 0);
    std::string msg(buffer);
    //msg.append(buffer);
    messageStream += msg;
}

void Server::PropagateCommand(int currClient, std::string &commands)
{
    std::set<int>::iterator replicant = this->replicants.begin();
    for(; replicant != this->replicants.end(); ++replicant)
    {
        if(*replicant != currClient)
        {
            HandleResponse(*replicant, commands);
            
                //HandleResponse(*replicant, "*3\r\n$8\r\nREPLCONF\r\n$6\r\nGETACK\r\n$1\r\n*\r\n");
        }
            //HandleResponse(*replicant, commands);
    }
}

void Server::PropagateToReplicants(std::string &messageStream, int numOfElements, std::vector<std::string> respArr)
{
    std::set<int>::iterator replicant = replicants.begin();
    for(; replicant != this->replicants.end(); ++replicant)
    {
        HandleMessageStream(messageStream, numOfElements, respArr, *replicant);
    }
}

std::string Server::HandleMessageStream(std::string& messageStream, int& numOfElements, std::vector<std::string>& respArr, int client_fd)
{
    std::string response = "";
    if(messageStream.empty())
    {
        return response;
    }
    size_t start = messageStream.find("*");
    if(start == 0 && numOfElements == 0)
    {
        numOfElements = NumberOfElements(messageStream);
    }
    if(respArr.size() < numOfElements)
    {
        AddToRespArr(messageStream, respArr);
    }
    if(respArr.size() == numOfElements)
    {
        response = HandleRespArr(respArr, client_fd);
        respArr.clear();
        numOfElements = 0;
    }
    return response;
}

int Server::NumberOfElements(std::string& messageStream)
{
  size_t end = messageStream.find("\r\n");
  std::string strNum = "";
  for(int i = 1; i < end; ++i)
  {
    strNum += messageStream[i];
  }
  messageStream = messageStream.substr(end + 2, messageStream.length());
  return stoi(strNum);
}

void Server::AddToRespArr(std::string& messageStream, std::vector<std::string>& respArr)
{

  size_t end = messageStream.find("\r\n");
  while(end != std::string::npos)
  {
    if(end == std::string::npos)
    {
      break;
    }

    std::string element = messageStream.substr(0, end);

    if(element.find("$") == std::string::npos || element == "$")
    {
        respArr.push_back(element);
    }

    messageStream = messageStream.substr(element.length() + 2, messageStream.length());

    end = messageStream.find("\r\n");
  }
}

std::string Server::HandleRespArr(std::vector<std::string>& respArr, int client_fd)
{
    std::string cmd = respArr[0];
    std::string response = "";
    auto command = commands.find(cmd);
    
    if(cmd == "MULTI" || (cmd != "EXEC" && cmd != "DISCARD" && cmd != "WATCH" && cmd != "UNWATCH" && multiManager->Contains(client_fd) && !multiManager->IsExecuting(client_fd)))
    {
        return Multi(respArr, client_fd);
    }
    else if(command != commands.end())
    {
        return command->second(respArr, client_fd);
    }
    return "+PONG\r\n";
}

std::string Server::Echo(std::vector<std::string> &respArr, int client_fd)
{
    return "$" + std::to_string(respArr[1].size()) + "\r\n" + respArr[1] + "\r\n";
}

std::string Server::Set(std::vector<std::string> &respArr, int client_fd)
{
    int time = 0;
    bool expires = false;
    if(storageEngine->BeingWatched(respArr[1]) && storageEngine->Watching(respArr[1]) != client_fd)
    {
        multiManager->OPLK(storageEngine->Watching(respArr[1]));
    }
    if(respArr.size() > 3)
    {
        time = stoi(respArr[4]);
        expires = true;
        if(respArr[3] == "EX")
        {
            time *= 1000;
        }
    }

    storageEngine->AddEntry(respArr[1], respArr[2], expires, time);

    return "+OK\r\n";
}

std::string Server::Get(std::vector<std::string> &respArr, int client_fd)
{
    std::string key = respArr[1];
    if(storageEngine->Contains(key) && !(storageEngine->CheckExpired(key)))
    {
        std::string value = storageEngine->GetValue(key);
        std::string resp = "$" + std::to_string(value.length()) + "\r\n" + value + "\r\n";
        return resp;
    }
    else
    {
        return "$-1\r\n";
    }
}

std::string Server::RPush(std::vector<std::string> &respArr, int client_fd)
{
   return Push(respArr, true);
}

std::string Server::LPush(std::vector<std::string> &respArr, int client_fd)
{
    return Push(respArr, false);
}

std::string Server::Push(std::vector<std::string> &respArr, bool right)
{
    std::string listKey = respArr[1];
    std::vector<std::string> entries;
    entries.assign(respArr.begin() + 2, respArr.end());

    storageEngine->AddEntriesToList(listKey, entries, right);

    int elementsInList = storageEngine->ElementsInList(listKey);

    return ":" + std::to_string(elementsInList) + "\r\n";
}

std::string Server::LRange(std::vector<std::string> &respArr, int client_fd)
{
    std::string listKey = respArr[1];
    int start = stoi(respArr[2]);
    int end = stoi(respArr[3]);
    std::vector<std::string> result = storageEngine->ElementsInRange(listKey, start, end);
    std::string strResult = "*" + std::to_string(result.size()) + "\r\n";
    
    for(int i = 0; i < result.size(); ++i)
    {
        strResult +=  "$" + std::to_string(result[i].length()) + "\r\n" + result[i] + "\r\n";
    }

    return strResult;
}

std::string Server::LLen(std::vector<std::string> &respArr, int client_fd)
{
    std::string listKey = respArr[1];
    int length = storageEngine->ElementsInList(listKey);
    return ":"  + std::to_string(length) + "\r\n";
}

std::string Server::LPop(std::vector<std::string> &respArr, int client_fd)
{
    return Pop(respArr, false);
}

std::string Server::RPop(std::vector<std::string> &respArr, int client_fd)
{
    return Pop(respArr, true);
}

std::string Server::BLPop(std::vector<std::string> &respArr, int client_fd)
{
    return BPop(respArr, false);
}

std::string Server::BRPop(std::vector<std::string> &respArr, int client_fd)
{
    return BPop(respArr, true);
}

std::string Server::BPop(std::vector<std::string> &respArr, bool right)
{
    float timeout = std::stof(respArr[2]);
    auto start = std::chrono::system_clock::now();
    auto now = std::chrono::system_clock::now();
    std::chrono::duration<double> diff(now - start);
    std::string listKey = respArr[1];
    std::string result;
    std::vector<std::string> bpopArr = {respArr[0], respArr[1]};
    std::chrono::duration<double> chrono_timeout(timeout);
    while(diff < chrono_timeout || timeout == 0)
    {
        result = Pop(bpopArr, right);
        if(result != "$-1\r\n")
        {
            break;
        }
        now = std::chrono::system_clock::now();
        diff = now - start;
    }
    if(result == "$-1\r\n")
    {
        return "*-1\r\n";
    }
    std::string arrLength = "*2\r\n";
    std::string elements = "$" + std::to_string(listKey.length()) + "\r\n" + listKey + "\r\n" + result;
    return arrLength + elements;
}

std::string Server::Pop(std::vector<std::string> &respArr, bool right)
{
    int numOfEntries = 1;
    std::string result = "";
    if(respArr.size() > 2)
    {
        numOfEntries = stoi(respArr[2]);
    }
    std::vector<std::string> entries = storageEngine->RemoveEntriesFromList(respArr[1], numOfEntries, right);
    if(entries.empty())
    {
        result = "$-1\r\n";
    }
    else if(entries.size() > 1)
    {
        result = "*" + std::to_string(entries.size()) + "\r\n";
    }
    for(int i = 0; i < entries.size(); ++i)
    {
        result += "$" + std::to_string(entries[i].length()) + "\r\n" + entries[i] + "\r\n";
    }
    return result;
}

std::string Server::Type(std::vector<std::string> &respArr, int client_fd)
{
    return "+" + storageEngine->GetType(respArr[1]) + "\r\n";
}

std::string Server::XAdd(std::vector<std::string> &respArr, int client_fd)
{
    std::string streamKey = respArr[1];
    std::string entryID = respArr[2];
    
    std::vector<std::string> keyValPairs;
    keyValPairs.assign(respArr.begin() + 3, respArr.end());
    std::string response = storageEngine->AddEntryToStream(streamKey, keyValPairs, entryID);
    if(response.find("ERR") != std::string::npos)
    {
        return "-" + response + "\r\n";
    }
    return "$" + std::to_string(response.length()) + "\r\n" + response + "\r\n";
}

std::string Server::XRange(std::vector<std::string> &respArr, int client_fd)
{
    std::string streamKey = respArr[1];
    std::string start = respArr[2];
    std::string end = respArr[3];
    std::map<std::string, std::vector<std::string>> entriesInRange = storageEngine->StreamEntriesInRange(streamKey, start, end);
    std::string response = "*" + std::to_string(entriesInRange.size()) + "\r\n";
    response += ParseRangeEntries(entriesInRange, "");
    return response;
}

std::string Server::XRead(std::vector<std::string> &respArr, int client_fd)
{
    if(respArr[1] == "block")
    {
        return XReadBlock(respArr);
    }
    int numOfStreams = (respArr.size() - 2) / 2;
    int i = 2;
    std::string end = "<>";
    std::string response = "*" + std::to_string(numOfStreams) + "\r\n";
    for(int start = 0; start < numOfStreams; ++start)
    {
        std::string streamKey = respArr[i];
        std::string strStart = respArr[i + numOfStreams];
        std::map<std::string, std::vector<std::string>> entriesInRange = storageEngine->StreamEntriesInRange(streamKey, strStart, end);
        response += ParseRangeEntries(entriesInRange, streamKey);
        ++i;
    }
    return response;
}

std::string Server::XReadBlock(std::vector<std::string> &respArr)
{
    std::string streamKey = respArr[4];
    std::string strStart = respArr[5];
    if(strStart == "$")
    {
        strStart = storageEngine->MaxStreamID(streamKey);
    }
    std::string end = "<>";
    std::string response = "*1\r\n";
    auto start = std::chrono::system_clock::now();
    auto now = std::chrono::system_clock::now();
    std::chrono::duration<double> diff(now - start);
    int timeout = stoi(respArr[2]) / 1000;
    std::chrono::duration<double> chrono_timeout(timeout);
    while(diff < chrono_timeout || timeout == 0)
    {
        std::map<std::string, std::vector<std::string>> entriesInRange = storageEngine->StreamEntriesInRange(streamKey, strStart, end);
        if(!entriesInRange.empty()) {
            response += ParseRangeEntries(entriesInRange, streamKey);
            return response;
        }
        now = std::chrono::system_clock::now();
        diff = now - start;
    }
    return "*-1\r\n";
}

std::string Server::ParseRangeEntries(std::map<std::string, std::vector<std::string>> &entriesInRange, std::string streamKey)
{
    std::string response = "";
    std::map<std::string, std::vector<std::string>>::iterator entry = entriesInRange.begin();
    for(; entry != entriesInRange.end(); ++entry)
    {
        response += "*2\r\n";
        if(!streamKey.empty())
        {
            response += "$" + std::to_string(streamKey.length()) + "\r\n" + streamKey + "\r\n";
            response += "*" + std::to_string(entriesInRange.size()) + "\r\n";
            response += "*2\r\n";
        }
        response += "$" + std::to_string(entry->first.length()) + "\r\n" + entry->first + "\r\n";
        response += "*" + std::to_string(entry->second.size() * 2) + "\r\n";
        for(int i = 0; i < entry->second.size(); ++i)
        {
            std::string strEntry = entry->second[i];
            std::string key = strEntry.substr(0, strEntry.find(" "));
            std::string val = strEntry.substr(strEntry.find(" ") + 1, strEntry.length());
            response += "$" + std::to_string(key.length()) + "\r\n" + key + "\r\n";
            response += "$" + std::to_string(val.length()) + "\r\n" + val + "\r\n";
        }
    }
    return response;
}

std::string Server::Incr(std::vector<std::string> &respArr, int client_fd)
{
    std::string key = respArr[1];
    std::string response = storageEngine->IncrementKeyValue(key);
    if(response.find("ERR") != std::string::npos)
    {
        response = "-" + response + "\r\n";
    }
    else
    {
        response = ":" + response + "\r\n";
    }
    return response;
}

std::string Server::Multi(std::vector<std::string>& respArr, int client_fd)
{
    if(respArr[0] == "MULTI")
    {
        multiManager->AddNewMulti(client_fd);
        return "+OK\r\n";
    }
    else
    {
        multiManager->AddToMulti(client_fd, respArr);
        return "+QUEUED\r\n";
    }
}

std::string Server::Exec(std::vector<std::string>& respArr, int client_fd)
{
    std::string response = "";
    if(multiManager->Contains(client_fd) && !multiManager->IsOPLK(client_fd))
    {
        int multiCommandCount = multiManager->MultiCommandCount(client_fd);
        response = "*" + std::to_string(multiCommandCount) + "\r\n";
        while(multiManager->Contains(client_fd))
        {
            std::vector<std::string> respArr = multiManager->Execute(client_fd);
            if(respArr.empty())
            {
                break;
            }
            response += HandleRespArr(respArr, client_fd);
        }
    }
    else if(multiManager->IsOPLK(client_fd))
    {
        multiManager->Discard(client_fd);
        return "*-1\r\n";
    }
    else
    {
        response = "-ERR EXEC without MULTI\r\n";
    }
    return response;
}

std::string Server::Discard(std::vector<std::string>& respArr, int client_fd)
{
    if(multiManager->Contains(client_fd))
    {
        multiManager->Discard(client_fd);
        return "+OK\r\n";
    }
    return "-ERR DISCARD without MULTI\r\n";
}

std::string Server::Watch(std::vector<std::string> &respArr, int client_fd)
{
    if(multiManager->Contains(client_fd))
    {
        return "-ERR WATCH inside MULTI is not allowed\r\n";
    }
    for(int i = 1; i < respArr.size(); ++i)
    {
        storageEngine->AddWatchedKey(respArr[i], client_fd);
    }
    return "+OK\r\n";
}

std::string Server::Unwatch(std::vector<std::string> &respArr, int client_fd)
{
    storageEngine->Unwatch();
    return "+OK\r\n";
}

std::string Server::Wait(std::vector<std::string> &respArr, int client_fd)
{
    waitCalled = true;
    int numOfReplicants = stoi(respArr[1]);
    int waitTimeMS = stoi(respArr[2]);
    auto last_time = std::chrono::steady_clock::now();
    const auto interval = std::chrono::milliseconds(waitTimeMS);
    while(numOfReplicants > waitCount)
    {
        auto now = std::chrono::steady_clock::now();
        if (now - last_time >= interval) {
            std::cout << "Wait ms passed!\n";
            break;
        }
    }
    std::string result = ":" + std::to_string(waitCount) + "\r\n";
    if(waitCount == 0)
    {
        int replicaCount = std::min((int)replicants.size(), replicaCount);
        result = ":" + std::to_string(replicaCount) + "\r\n";
    }
    waitCount = 0;
    return result;
}

std::string Server::Info(std::vector<std::string> &respArr, int client_fd)
{
    std::string role = "master";
    if(replicant)
    {
        role = "slave";
    }
    else
    {
        information["master_repl_offset"] = "0";
        information["master_replid"] = "8371b4fb1155b71f4a04d3e1bc3e18c4a990aeeb";
    }

    information["role"] = role;
    std::unordered_map<std::string, std::string>::iterator info = information.begin();

    std::string infoOut = "";
    for(; info != information.end(); ++info)
    {
        infoOut += info->first + ":" + info->second + "\r\n";
    }
    infoOut = "$" + std::to_string(infoOut.length()) + "\r\n" + infoOut + "\r\n";
    return infoOut;
}

std::string Server::Replconf(std::vector<std::string> &respArr, int client_fd)
{
    return "+OK\r\n";
}

std::string Server::Psync(std::vector<std::string> &respArr, int client_fd)
{
    std::string psync = "+FULLRESYNC 8371b4fb1155b71f4a04d3e1bc3e18c4a990aeeb 0\r\n";
    std::string hexSnapshot = "524544495330303131fa0972656469732d76657205372e322e30fa0a72656469732d62697473c040fa056374696d65c26d08bc65fa08757365642d6d656dc2b0c41000fa08616f662d62617365c000fff06e3bfec0ff5aa2";
    std::vector<uint8_t> bytes;
    bytes.reserve(hexSnapshot.length() / 2);
    for (size_t i = 0; i < hexSnapshot.length(); i += 2) {
        uint8_t byte = static_cast<uint8_t>(std::stoul(hexSnapshot.substr(i, 2), nullptr, 16));
        bytes.push_back(byte);
    }
    std::string rdb_str(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::string header = "$" + std::to_string(bytes.size()) + "\r\n" + rdb_str;
    this->replicants.insert(client_fd);
    return psync + header;
}

std::string Server::Config(std::vector<std::string> &respArr, int client_fd)
{
    std::string command = respArr[1];
    std::string arg = respArr[2];
    if(args.contains(arg))
    {
        std::string argLength = "$" + std::to_string(arg.length()) + "\r\n";
        std::string value = args[arg];
        std::string valueLength = "$" + std::to_string(value.length()) + "\r\n";
        return "*2\r\n" + argLength + arg + "\r\n" + valueLength + value + "\r\n";
    }
    return std::string();
}

void Server::HandleResponse(int client_fd, std::string response)
{
    while(response.length() > 0)
    {
        int end = std::min((int)response.length(), 64);
        std::string toSend = response.substr(0, end);
        send(client_fd, toSend.data(), toSend.size(), 0);
        response = response.substr(end, response.length());
    }
}