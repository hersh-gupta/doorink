#pragma once
#include <functional>
#include <string>

namespace net {
bool join(const std::string& network, const std::string& password);
bool joined();
std::string problem();  // what went wrong first since join(), such as "request 2: answer 429". Empty: nothing.
std::string address();  // on the home network, such as 192.168.1.20
void off();
bool syncClock();  // from the internet, into the system clock. Keeps the time zone that is set.
// True only for a complete 200 answer from a server whose certificate checks out.
bool get(const std::string& url, std::string& body);
// The same, in pieces, for answers that are too large to hold. `agent` is what it says it is.
using Piece = std::function<void(const char*, size_t)>;
bool get(const std::string& url, const Piece& piece, const char* agent = "doorink");
// Reads a large answer in pieces. `version` is the server's label for the copy already held: when it still matches,
// nothing more is downloaded. On Read it holds the new label, which may be empty.
enum class Fetched { Failed, Unchanged, Read };
Fetched stream(const std::string& url, std::string& version, const Piece& piece);
void closeConnection();
}  // namespace net
