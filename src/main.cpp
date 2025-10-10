#include "Async/Loop.hpp"
#include "Data/DataBase.hpp"
#include "Server/Server.hpp"
#include "Utils/Logger.hpp"

auto main() -> int {
  initLogging();
  log(info, "Initializing database...");
  Data::DataBase db("database.db");
  log(info, "Database initialized successfully.");

  log(info, "Creating server instance...");
  Server server(Async::Loop::getIOContext(), 8080, db);
  log(info, "Server instance created for port 8080.");

  log(info, "Submitting server accept task to the loop.");
  Async::Loop::submit(server.accept_loop());

  log(info, "Starting main application loop...");
  Async::Loop::run();
  log(info, "Main application loop finished.");
}
