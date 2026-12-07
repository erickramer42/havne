
#pragma once

#include <QObject>

class FakeBtSocket : public QObject
{
    Q_OBJECT

public:
    enum class SocketState { UnconnectedState, ConnectedState, ClosingState };

    explicit FakeBtSocket(SocketState state, QObject* parent = nullptr)
        : QObject(parent), m_state(state)
    {}

    SocketState state() const { return m_state; }
    void setState(SocketState state)
    {
        m_state = state;
        emit stateChanged(state);
    }

signals:
    void stateChanged(FakeBtSocket::SocketState state);

private:
    SocketState m_state;
};
