#pragma once

#include "mtproto/details/mtproto_abstract_socket.h"
#include <QtWebSockets/QWebSocket>
#include <QtWebSockets/QWebSocketHandshakeOptions>
#include <QtCore/QtEndian>

namespace MTP::details {

// MTProto handles framing and encryption. QWebSocket provides a verified
// TLS channel and RFC 6455 framing. Only binary messages enter the stream.
class ShadeWebSocket final : public AbstractSocket {
public:
	explicit ShadeWebSocket(not_null<QThread*> thread)
	: AbstractSocket(thread) {
		_socket.moveToThread(thread);
		_socket.setProxy(QNetworkProxy::NoProxy);
		_socket.setMaxAllowedIncomingFrameSize(kMax);
		_socket.setMaxAllowedIncomingMessageSize(kMax);
		connect(&_socket, &QWebSocket::connected, this, [=] {
			if (_socket.subprotocol() != u"binary"_q) {
				fail();
			} else {
				_connected.fire({});
			}
		}, Qt::QueuedConnection);
		connect(&_socket, &QWebSocket::disconnected, this, [=] {
			_disconnected.fire({});
		}, Qt::QueuedConnection);
		connect(&_socket, &QWebSocket::errorOccurred, this, [=] {
			fail();
		}, Qt::QueuedConnection);
		connect(&_socket, &QWebSocket::textMessageReceived, this, [=] {
			fail();
		}, Qt::QueuedConnection);
		connect(&_socket, &QWebSocket::binaryMessageReceived, this,
			[=](const QByteArray &data) {
				if (data.isEmpty()) {
					return;
				}
				if (data.size() > kMax - _pending.size()) {
					return fail();
				}
				if (_pending.isEmpty()) {
					_pending = data;
				} else {
					_pending.append(data);
				}
				_readyRead.fire({});
			}, Qt::QueuedConnection);
	}

	void connectToHost(const QString &address, int port) override {
		auto options = QWebSocketHandshakeOptions();
		options.setSubprotocols({ u"binary"_q });
		_socket.open(QUrl(u"wss://%1/apiws"_q.arg(address)), options);
	}
	bool isGoodStartNonce(bytes::const_span nonce) override {
		const auto first = qFromUnaligned<uint32>(nonce.data());
		return (first & 255) != 0xEF
			&& first != 0x44414548 && first != 0x54534F50
			&& first != 0x20544547 && first != 0xEEEEEEEE
			&& first != 0xDDDDDDDD && first != 0x02010316
			&& qFromUnaligned<uint32>(nonce.data() + 4) != 0;
	}
	void timedOut() override {
		_socket.abort();
	}
	bool isConnected() override {
		return _socket.state() == QAbstractSocket::ConnectedState;
	}
	bool hasBytesAvailable() override {
		return !_pending.isEmpty();
	}
	int64 read(bytes::span buffer) override {
		const auto n = std::min(qsizetype(buffer.size()), _pending.size());
		memcpy(buffer.data(), _pending.constData(), n);
		_pending.remove(0, n);
		if (_pending.isEmpty()) {
			_pending = QByteArray();
		}
		return n;
	}
	void write(bytes::const_span prefix, bytes::const_span buffer) override {
		const auto send = [&](bytes::const_span data) {
			return _socket.sendBinaryMessage(QByteArray::fromRawData(
				reinterpret_cast<const char*>(data.data()), data.size()))
				== qsizetype(data.size());
		};
		if ((!prefix.empty() && !send(prefix)) || !send(buffer)) {
			QMetaObject::invokeMethod(this, [=] { fail(); }, Qt::QueuedConnection);
		}
	}
	int32 debugState() override {
		return int(_socket.state());
	}
	QString debugPostfix() const override {
		return u"/WSS"_q;
	}

private:
	void fail() {
		_error.fire({});
	}
	static constexpr qsizetype kMax = 64 * 1024 * 1024 + 16;
	QWebSocket _socket{ u"https://web.telegram.org"_q };
	QByteArray _pending;
};

} // namespace MTP::details
