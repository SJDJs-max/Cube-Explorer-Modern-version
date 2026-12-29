#pragma once

#include <QObject>
#include <QTcpServer>
#include <functional>

class QTcpSocket;

// The original "Web Server": a browser address such as
//   http://localhost:8081/?UUUUUUUUURRRRRRRRR...   (54 facelets, URFDLB)
// adds the cube to the main window and answers with a solving maneuver.
// ?getLast repeats the last maneuver, ?clear empties the main window. The
// Web Cam commands (?status, ?scan, ?transfer, ?connect) are not available.
class WebServer final : public QObject {
  public:
    using Reply = std::function<void(const QString &)>;
    struct Host {
        std::function<bool()> ready;
        std::function<void(const std::string &facelets, Reply)> solve;
        std::function<QString()> last;
        std::function<bool()> clear; // false: not possible right now
    };
    explicit WebServer(Host host, QObject *parent = nullptr);

    // Accepts only this computer unless `network` is set.
    bool start(quint16 port, bool network);
    void stop();
    [[nodiscard]] bool running() const { return server_.isListening(); }
    [[nodiscard]] quint16 port() const { return server_.serverPort(); }
    [[nodiscard]] QString errorString() const { return server_.errorString(); }

  private:
    Host host_;
    QTcpServer server_;
    bool network_ = false;
    void accept(QTcpSocket *socket);
    void handle(QTcpSocket *socket, const QByteArray &request);
};
