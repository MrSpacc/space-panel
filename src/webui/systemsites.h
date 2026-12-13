// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QHash>
#include <QJsonArray>
#include <QStringList>

namespace Sites::System
{
    struct Block
    {
        QStringList names;
        QString type;
        QString target;
        qsizetype first = 0;
        qsizetype last = 0;
        qsizetype targetLine = -1;
        qsizetype targetOffset = -1;
        qsizetype targetSize = 0;
        bool enabled = true;
        bool writable = false;

        QStringList changed(QStringList lines, const QString &action, const QString &value, int panelPort) const;
    };

    QList<Block> parse(const QStringList &lines, const QString &engine, int panelPort, const QStringList &protectedNames);
    QJsonArray discover(int panelPort, QString &error);
    QString apply(int panelPort, const QString &action, const QHash<QString, QString> &params);
}
