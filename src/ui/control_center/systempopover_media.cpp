#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "systemstatus.h"
#ifdef Q_OS_WIN
#include "windowsnative.h"
#endif
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <memory>

#ifdef Q_OS_LINUX
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#endif

using namespace SystemPopoverUi;

void SystemPopover::buildMediaCard(QWidget *page)
{
    // ---- MPRIS Now Playing Card (Auto-Hidden When Nothing Playing) ----
    m_mprisCard = new QWidget(page);
    m_mprisCard->setObjectName(QStringLiteral("bentoGroup"));
    auto *mRow = new QHBoxLayout(m_mprisCard);
    mRow->setContentsMargins(9, 8, 9, 8);
    mRow->setSpacing(8);

    auto *artBadge = new SmoothCircleBadge(m_mprisCard);
    styleCircleBadge(artBadge, FloatingIcons::Music, QColor(59, 130, 246, 75), QColor("#bae6fd"), 34);
    mRow->addWidget(artBadge);

    auto *mText = new QVBoxLayout();
    mText->setContentsMargins(0, 0, 0, 0);
    mText->setSpacing(1);
    m_mprisTitleLbl = new QLabel(m_mprisCard);
    m_mprisTitleLbl->setObjectName(QStringLiteral("rowTitle"));
    m_mprisArtistLbl = new QLabel(m_mprisCard);
    m_mprisArtistLbl->setObjectName(QStringLiteral("rowSub"));
    mText->addWidget(m_mprisTitleLbl);
    mText->addWidget(m_mprisArtistLbl);
    mRow->addLayout(mText, 1);

    auto makeMediaBtn = [&](FloatingIcons::Icon icon, const QString &method) {
        auto *b = new SmoothCircleButton(m_mprisCard);
        b->setObjectName(QStringLiteral("mediaBtn"));
        b->setCircleColors(QColor(255, 255, 255, 12), QColor(255, 255, 255, 22),
                           QColor(255, 255, 255, 24), QColor(255, 255, 255, 46));
        b->setVectorIcon(icon, QColor("#f1f5f9"), 15);
        b->setMinimumSize(32, 32);
        AdaptiveUi::fitButton(b);
        const QString label = method == QLatin1String("Previous") ? UiLanguage::text("上一首")
            : method == QLatin1String("Next") ? UiLanguage::text("下一首") : UiLanguage::text("播放或暂停");
        b->setToolTip(label);
        b->setAccessibleName(label);
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QToolButton::clicked, this, [this, method] { triggerMprisAction(method); });
        return b;
    };
    mRow->addWidget(makeMediaBtn(FloatingIcons::MediaPrev, QStringLiteral("Previous")));
    m_mprisPlayBtn = makeMediaBtn(FloatingIcons::MediaPlay, QStringLiteral("PlayPause"));
    mRow->addWidget(m_mprisPlayBtn);
    mRow->addWidget(makeMediaBtn(FloatingIcons::MediaNext, QStringLiteral("Next")));

    m_mprisCard->hide();
}

void SystemPopover::setMprisPreviewForTest(const QString &title, const QString &artist, bool playing)
{
    m_mprisTitle = title;
    m_mprisArtist = artist;
    m_mprisPlaying = playing;
    m_mprisVisible = !title.isEmpty();
    applyMprisVisuals();
}

void SystemPopover::applyMprisVisuals()
{
    if (!m_mprisCard) return;
    m_mprisCard->setVisible(m_mprisVisible);
    if (m_mprisVisible) {
        AdaptiveUi::configureElidedDataLabel(m_mprisTitleLbl, m_mprisTitle);
        if (m_mprisArtist.isEmpty()) setStatusText(m_mprisArtistLbl, UiLanguage::text("正在播放"));
        else AdaptiveUi::configureElidedDataLabel(m_mprisArtistLbl, m_mprisArtist);
        if (auto *sb = dynamic_cast<SmoothCircleButton *>(m_mprisPlayBtn)) {
            sb->setVectorIcon(m_mprisPlaying ? FloatingIcons::MediaPause : FloatingIcons::MediaPlay,
                              QColor("#ffffff"), 14);
        } else {
            m_mprisPlayBtn->setIcon(FloatingIcons::make(
                m_mprisPlaying ? FloatingIcons::MediaPause : FloatingIcons::MediaPlay,
                QColor("#ffffff"), 14));
        }
    }
    updatePopoverHeight();
}

void SystemPopover::refreshMpris()
{
#ifdef Q_OS_LINUX
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    auto bus = QDBusConnection::sessionBus();
    auto listMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ListNames"));
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(listMsg, 800), this);
    QPointer<SystemPopover> self(this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [self, w] {
        const QDBusPendingReply<QStringList> rep = *w;
        w->deleteLater();
        if (!self || rep.isError()) return;

        QStringList players;
        for (const QString &name : rep.value()) {
            if (name.startsWith(QLatin1String("org.mpris.MediaPlayer2.")))
                players.append(name);
        }
        if (players.isEmpty()) {
            self->m_mprisService.clear();
            self->m_mprisVisible = false;
            self->applyMprisVisuals();
            return;
        }

        // Probe players asynchronously and pick Playing over Paused
        struct ProbeState {
            int remaining = 0;
            QString bestService;
            QString bestTitle;
            QString bestArtist;
            bool bestPlaying = false;
            int bestScore = 0;
        };
        auto state = std::make_shared<ProbeState>();
        state->remaining = players.size();

        auto bus = QDBusConnection::sessionBus();
        for (const QString &svc : players) {
            auto propMsg = QDBusMessage::createMethodCall(
                svc, QStringLiteral("/org/mpris/MediaPlayer2"),
                QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
            propMsg << QStringLiteral("org.mpris.MediaPlayer2.Player");
            auto *pw = new QDBusPendingCallWatcher(bus.asyncCall(propMsg, 800), self);
            connect(pw, &QDBusPendingCallWatcher::finished, self, [self, pw, svc, state] {
                const QDBusPendingReply<QVariantMap> r = *pw;
                pw->deleteLater();
                if (!self) return;
                if (!r.isError()) {
                    const QVariantMap props = r.value();
                    const QString status = props.value(QStringLiteral("PlaybackStatus")).toString();
                    QVariantMap meta;
                    const QVariant metaVar = props.value(QStringLiteral("Metadata"));
                    if (metaVar.canConvert<QVariantMap>()) {
                        meta = metaVar.toMap();
                    } else if (metaVar.canConvert<QDBusArgument>()) {
                        const QDBusArgument arg = metaVar.value<QDBusArgument>();
                        arg >> meta;
                    }
                    const QString title = meta.value(QStringLiteral("xesam:title")).toString().trimmed();
                    const QStringList artists = meta.value(QStringLiteral("xesam:artist")).toStringList();
                    QString artist = artists.join(QStringLiteral(", ")).trimmed();
                    if (artist.isEmpty()) {
                        artist = svc.section(QLatin1Char('.'), 3, 3);
                    }
                    const bool playing = (status == QLatin1String("Playing"));
                    const bool paused = (status == QLatin1String("Paused"));
                    int score = 0;
                    if (playing && !title.isEmpty()) score = 4;
                    else if (playing) score = 3;
                    else if (paused && !title.isEmpty()) score = 2;
                    if (score > state->bestScore) {
                        state->bestScore = score;
                        state->bestService = svc;
                        state->bestTitle = title.isEmpty() ? artist : title;
                        state->bestArtist = artist;
                        state->bestPlaying = playing;
                    }
                }
                if (--state->remaining == 0) {
                    if (state->bestScore > 0) {
                        self->m_mprisService = state->bestService;
                        self->m_mprisTitle = state->bestTitle;
                        self->m_mprisArtist = state->bestArtist;
                        self->m_mprisPlaying = state->bestPlaying;
                        self->m_mprisVisible = true;
                    } else {
                        self->m_mprisService.clear();
                        self->m_mprisVisible = false;
                    }
                    self->applyMprisVisuals();
                }
            });
        }
    });
#elif defined(Q_OS_MACOS)
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    QPointer<SystemPopover> self(this);
    SystemStatusMac::queryNowPlayingAsync(
        this, [self](const QString &title, const QString &artist, bool playing, bool visible) {
            if (!self) return;
            self->m_mprisTitle = title;
            self->m_mprisArtist = artist;
            self->m_mprisPlaying = playing;
            self->m_mprisVisible = visible;
            self->applyMprisVisuals();
        });
#endif
}

void SystemPopover::triggerMprisAction(const QString &method)
{
#ifdef Q_OS_LINUX
    if (m_mprisService.isEmpty()) return;
    auto msg = QDBusMessage::createMethodCall(
        m_mprisService, QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"), method);
    QDBusConnection::sessionBus().asyncCall(msg, 600);
    if (method == QLatin1String("PlayPause")) {
        m_mprisPlaying = !m_mprisPlaying;
        applyMprisVisuals();
    }
    QPointer<SystemPopover> self(this);
    QTimer::singleShot(320, this, [self] {
        if (self) self->refreshMpris();
    });
#elif defined(Q_OS_MACOS)
    SystemStatusMac::sendMediaCommand(method);
    if (method == QLatin1String("PlayPause")) {
        m_mprisPlaying = !m_mprisPlaying;
        applyMprisVisuals();
    }
    QPointer<SystemPopover> self(this);
    QTimer::singleShot(350, this, [self] {
        if (self) self->refreshMpris();
    });
#elif defined(Q_OS_WIN)
    std::uint16_t vk = 0xB3; // VK_MEDIA_PLAY_PAUSE
    if (method == QLatin1String("Previous")) vk = 0xB1; // VK_MEDIA_PREV_TRACK
    else if (method == QLatin1String("Next")) vk = 0xB0; // VK_MEDIA_NEXT_TRACK
    WindowsNative::sendMediaKey(vk);
    if (method == QLatin1String("PlayPause")) {
        m_mprisPlaying = !m_mprisPlaying;
        applyMprisVisuals();
    }
#else
    Q_UNUSED(method);
#endif
}
