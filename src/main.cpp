#include <iostream>

#include <server.h>


int main(int argc, char* argv[]) {
  // Flush after every std::cout / std::cerr
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  

  int port = 6379;
  bool replicant = false;
  std::map<std::string, std::string> args;
  for(int i = 0; i < argc; ++i)
  {
    std::string arg = argv[i];
    if(arg == "--port")
    {
      std::string strPort = argv[i+1];
      port = stoi(strPort);
    }
    else if(arg == "--replicaof")
    {
      replicant = true;
    }
    else if(arg.find("--") != std::string::npos)
    {
      arg = arg.substr(2, arg.length());
      args[arg] = argv[i+1];
    }
  }

  Server server(port, replicant);
  server.SetArgs(args);

  server.Run();

  server.Close();

  return 0;
}
