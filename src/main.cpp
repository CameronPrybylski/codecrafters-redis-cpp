#include <iostream>

#include <server.h>


int main(int argc, char* argv[]) {
  // Flush after every std::cout / std::cerr
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  

  int port = 6379;
  bool replicant = false;
  for(int i = 0; i < argc; ++i)
  {
    std::string arg = argv[i];
    if(arg == "--port")
    {
      std::string strPort = argv[i+1];
      port = stoi(strPort);
    }
    if(arg == "--replicaof")
    {
      replicant = true;
    }
  }

  Server server(port, replicant);

  server.Run();

  server.Close();

  return 0;
}
