#ifndef OXYGEN_DOWNLOADREPLY_H
#define OXYGEN_DOWNLOADREPLY_H

#include <QCryptographicHash>
#include <QFileDevice>
#include <QNetworkReply>
#include <QPointer>

#include <memory>
#include <utility>

inline constexpr int DownloadTransferTimeoutMs = 60 * 1000;
inline constexpr qint64 DownloadReadBufferBytes = 256LL * 1024;

inline void cancelDownload(QPointer<QNetworkReply> &active, const QObject *receiver)
{
    if (auto *reply = active.data()) {
        active.clear();
        reply->disconnect(receiver);
        reply->abort();
        reply->deleteLater();
    }
}

// All network callbacks stay on the receiver's thread. Clearing the active reply before
// completion lets the caller start its next download immediately.
template <class Consume, class Finished>
void receiveDownload(QPointer<QNetworkReply> &active,
                     QObject *receiver,
                     Consume consume,
                     Finished finished)
{
    auto *reply = active.data();
    const auto drain = [reply, consume = std::move(consume)] {
        if (reply->bytesAvailable() && !consume(reply->readAll()) && !reply->isFinished()) {
            reply->abort();
        }
    };
    QObject::connect(reply, &QNetworkReply::readyRead, receiver, drain);
    QObject::connect(reply,
                     &QNetworkReply::finished,
                     receiver,
                     [&active, reply, drain, finished = std::move(finished)] {
                         drain();
                         active.clear();
                         reply->deleteLater();
                         finished(reply);
                     });
}

template <class Finished>
void readDownload(QPointer<QNetworkReply> &active,
                  QObject *receiver,
                  qsizetype limit,
                  Finished finished)
{
    active->setReadBufferSize(DownloadReadBufferBytes);
    auto bytes = std::make_shared<QByteArray>();
    receiveDownload(
        active,
        receiver,
        [bytes, limit](const QByteArray &chunk) {
            bytes->append(chunk);
            return bytes->size() <= limit;
        },
        [bytes, finished = std::move(finished)](QNetworkReply *reply) {
            finished(reply, std::move(*bytes));
        });
}

enum class DownloadError : quint8 {
    None,
    TooLarge,
    Write,
    Network,
    Flush
};

// Stream to disk so package delivery and artifact downloads never buffer a whole file.
// The destination stays open for the caller. A digest, when requested, covers the bytes written.
template <class Finished>
void saveDownload(QPointer<QNetworkReply> &active,
                  QObject *receiver,
                  QFileDevice &file,
                  qint64 limit,
                  QCryptographicHash *digest,
                  Finished finished)
{
    auto error = std::make_shared<DownloadError>(DownloadError::None);
    receiveDownload(
        active,
        receiver,
        [error, &file, limit, digest](const QByteArray &chunk) {
            if (*error != DownloadError::None) {
                return false;
            }
            if (file.pos() + chunk.size() > limit) {
                *error = DownloadError::TooLarge;
            } else if (file.write(chunk) != chunk.size()) {
                *error = DownloadError::Write;
            } else if (digest) {
                digest->addData(chunk);
            }
            return *error == DownloadError::None;
        },
        [error, &file, finished = std::move(finished)](QNetworkReply *reply) {
            if (*error == DownloadError::None) {
                if (reply->error() != QNetworkReply::NoError ||
                    reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
                    *error = DownloadError::Network;
                } else if (!file.flush()) {
                    *error = DownloadError::Flush;
                }
            }
            finished(*error, reply);
        });
}

#endif
