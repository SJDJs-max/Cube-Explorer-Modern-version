#include "web_server.hpp"

#include <QHostAddress>
#include <QPointer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

namespace {
constexpr int kRequestLimit = 16 * 1024;

void respond(QTcpSocket *socket, const QString &text, const char *status = "200 OK") {
    if (!socket || socket->state() != QAbstractSocket::ConnectedState)
        return;
    socket->write(QByteArray("HTTP/1.0 ") + status +
                  "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n"
                  "<HTML><BODY>\r\n" +
                  text.toHtmlEscaped().toUtf8() + "\r\n</BODY></HTML>\r\n");
    socket->disconnectFromHost();
}

QByteArray header(const QByteArray &request, const QByteArray &name) {
    for (const auto &line : request.split('\n')) {
        const auto colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().compare(name, Qt::CaseInsensitive) == 0)
            return line.mid(colon + 1).trimmed();
    }
    return {};
}
} // namespace

WebServer::WebServer(Host host, QObject *parent) : QObject(parent), host_(std::move(host)) {
    connect(&server_, &QTcpServer::newConnection, this, [this] {
        while (auto *socket = server_.nextPendingConnection())
            accept(socket);
    });
}

bool WebServer::start(quint16 port, bool network) {
    stop();
    network_ = network;
    return server_.listen(network ? QHostAddress(QHostAddress::Any) : QHostAddress(QHostAddress::LocalHost), port);
}

void WebServer::stop() {
    server_.close();
}

void WebServer::accept(QTcpSocket *socket) {
    socket->setParent(this);
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    // Give up on clients that connect without sending a request.
    auto *timeout = new QTimer(socket);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, socket, [socket] { socket->abort(); });
    timeout->start(10000);
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, timeout] {
        const auto buffered = socket->peek(kRequestLimit + 1);
        if (!buffered.contains("\r\n\r\n") && !buffered.contains("\n\n")) {
            if (buffered.size() > kRequestLimit)
                respond(socket, "invalid request", "431 Request Header Fields Too Large");
            return;
        }
        disconnect(socket, &QTcpSocket::readyRead, this, nullptr);
        timeout->stop();
        handle(socket, socket->readAll());
    });
}

void WebServer::handle(QTcpSocket *socket, const QByteArray &request) {
    const auto line = request.left(request.indexOf('\n')).trimmed().split(' ');
    if (line.size() < 2 || line[0] != "GET") {
        respond(socket, "invalid request", "400 Bad Request");
        return;
    }
    // Requests change the main window, so other web sites must not be able to
    // send them through the user's browser. Typing the address is "none".
    const auto site = header(request, "Sec-Fetch-Site").toLower();
    const auto name = QUrl("http://" + QString::fromLatin1(header(request, "Host"))).host().toLower();
    const bool local = name.isEmpty() || name == "localhost" || name == "127.0.0.1";
    if (site == "cross-site" || site == "same-site" || (!network_ && !local)) {
        respond(socket, "forbidden", "403 Forbidden");
        return;
    }
    const auto target = QUrl::fromPercentEncoding(line[1]);
    const auto question = target.indexOf('?');
    const auto command = question < 0 ? QString{} : target.mid(question + 1).trimmed();
    const auto lower = command.toLower();
    if (command.isEmpty() || !host_.ready()) {
        respond(socket, "invalid request");
    } else if (lower.startsWith("getlast")) {
        const auto last = host_.last();
        respond(socket, last.isNull() ? "Buffer is empty!" : last);
    } else if (lower == "clear") {
        respond(socket, host_.clear() ? "Done!" : "Cube Explorer is busy. Please wait.");
    } else if (lower.startsWith("status") || lower.startsWith("scan") || lower.startsWith("transfer") ||
               lower.startsWith("connect")) {
        respond(socket, "Web Cam functions are not available.");
    } else {
        // As documented, characters other than the six face letters are skipped.
        std::string facelets;
        for (const QChar c : command.toUpper())
            if (facelets.size() < 54 && QStringLiteral("URFDLB").contains(c))
                facelets += c.toLatin1();
        host_.solve(facelets, [socket = QPointer<QTcpSocket>(socket)](const QString &answer) { respond(socket, answer); });
    }
}
