#include <Geode/Geode.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/binding/CustomSongWidget.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/LevelTools.hpp>
#include <Geode/binding/MusicDownloadManager.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/binding/SongInfoObject.hpp>

#include <algorithm>
#include <filesystem>
#include <string>

using namespace geode::prelude;

// Tamano del cuadro compacto (antes de aplicar la escala)
static constexpr float BOX_W = 280.f;
static constexpr float BOX_H = 54.f;

// GD y Jukebox vuelven a acomodar el widget cuando descargas o cambias la
// cancion, por eso el diseno compacto se reaplica en cada frame.
class CompactLayout : public CCNode {
    CustomSongWidget* m_widget = nullptr;

    void place(CCNode* node, float x, float y) {
        if (!node || !node->getParent()) return;
        auto world = m_widget->convertToWorldSpace({x, y});
        node->setPosition(node->getParent()->convertToNodeSpace(world));
    }

    void hide(CCNode* node) {
        if (node) node->setVisible(false);
    }

public:
    static CompactLayout* create(CustomSongWidget* widget) {
        auto ret = new CompactLayout();
        if (ret->init()) {
            ret->m_widget = widget;
            ret->autorelease();
            ret->scheduleUpdate();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void apply() {
        auto w = m_widget;

        // Fila "By:" y boton "More" fuera
        hide(w->m_artistLabel);
        hide(w->m_moreBtn);
        hide(w->m_ncsLogo);
        hide(w->m_playbackBtn);
        hide(w->m_selectSongBtn);

        if (auto bg = w->m_bgSpr) {
            bg->setContentSize({BOX_W / bg->getScaleX(), BOX_H / bg->getScaleY()});
            place(bg, 0.f, 0.f);
        }

        if (auto title = w->m_songLabel) {
            title->limitLabelWidth(200.f, .6f, .1f);
            place(title, -8.f, 10.f);
        }
        if (auto id = w->m_songIDLabel) {
            id->limitLabelWidth(200.f, .38f, .1f);
            place(id, -8.f, -13.f);
        }
        if (auto error = w->m_errorLabel) {
            error->limitLabelWidth(200.f, .4f, .1f);
            place(error, -8.f, -13.f);
        }

        // Barra de progreso de la descarga (la de relleno es hija de esta)
        if (auto groove = w->m_sliderGroove) {
            place(groove, -8.f, -13.f);
        }

        // Descargar / cancelar / borrar comparten el lado derecho
        place(w->m_downloadBtn, 116.f, -3.f);
        place(w->m_cancelDownloadBtn, 116.f, -3.f);
        place(w->m_deleteBtn, 118.f, -5.f);
        place(w->m_getSongInfoBtn, 116.f, -3.f);
        // Lista de canciones/SFX en niveles con varias musicas
        place(w->m_infoBtn, BOX_W / 2 - 6.f, BOX_H / 2 - 6.f);

        // Disco de Jukebox en la esquina de arriba a la izquierda
        if (auto menu = w->getChildByID("fleym.nongd/nong-menu")) {
            if (menu->getChildByIDRecursive("fleym.nongd/song-name-label")) {
                // opcion "Old popup flow" de Jukebox: el titulo es el boton
                hide(w->m_songLabel);
                place(menu, -8.f, 10.f);
            }
            else {
                place(menu, -BOX_W / 2 + 6.f, BOX_H / 2 - 4.f);
            }
        }
    }

    void update(float) override {
        this->apply();
    }
};

static std::string fileStamp(std::string const& path) {
    std::error_code ec;
    std::filesystem::path file(std::u8string(path.begin(), path.end()));
    auto size = std::filesystem::file_size(file, ec);
    return path + ":" + (ec ? std::string("-") : std::to_string(size)) + ";";
}

// Cambia si se descarga, borra o reemplaza cualquier audio del nivel
static std::string audioSnapshot(GJGameLevel* level) {
    std::string out;
    auto mdm = MusicDownloadManager::sharedState();

    auto addList = [&](std::string const& list, bool sfx) {
        for (auto const& part : string::split(list, ",")) {
            auto id = numFromString<int>(part);
            if (!id) continue;
            std::string path = sfx ? mdm->pathForSFX(id.unwrap()) : mdm->pathForSong(id.unwrap());
            out += fileStamp(path);
        }
    };
    addList(level->m_songIDs, false);
    addList(level->m_sfxIDs, true);

    // La principal va al final: Jukebox recuerda la ultima que se consulto
    std::string main = level->getAudioFileName();
    out += fileStamp(main);
    return out;
}

class $modify(PauseSongLayer, PauseLayer) {
    struct Fields {
        std::string snapshot;
        bool hasWidget = false;
    };

    void customSetup() {
        PauseLayer::customSetup();

        auto playLayer = PlayLayer::get();
        if (!playLayer || !playLayer->m_level) return;
        auto level = playLayer->m_level;

        bool official = level->m_songID == 0;
        SongInfoObject* song = nullptr;
        if (official) {
            song = LevelTools::getSongObject(level->m_audioTrack);
        }
        else {
            song = MusicDownloadManager::sharedState()->getSongInfoObject(level->m_songID);
            if (!song) song = SongInfoObject::create(level->m_songID);
        }
        if (!song) return;

        auto widget = CustomSongWidget::create(
            song, nullptr,
            false,      // elegir otra cancion
            false,      // boton de reproducir
            !official,  // boton de descargar
            official,   // cancion oficial
            false,
            false,      // biblioteca de musica
            0,
            false,      // favorito
            false       // boton de uso
        );
        if (!widget) return;

        if (!level->m_songIDs.empty() || !level->m_sfxIDs.empty()) {
            widget->updateWithMultiAssets(level->m_songIDs, level->m_sfxIDs, level->m_songSize);
        }

        widget->setID("song-widget"_spr);
        this->placeSongWidget(widget);
        this->addChild(widget, 10);

        if (!official) widget->getSongInfoIfUnloaded();

        auto layout = CompactLayout::create(widget);
        layout->setID("compact-layout"_spr);
        widget->addChild(layout);
        layout->apply();

        // Para que los botones respondan dentro del menu de pausa
        handleTouchPriority(this);

        m_fields->snapshot = audioSnapshot(level);
        m_fields->hasWidget = true;
    }

    // Debajo de las barras de volumen, sin salirse de la pantalla
    void placeSongWidget(CustomSongWidget* widget) {
        auto winSize = CCDirector::get()->getWinSize();

        float sliderY = 75.f;
        if (m_musicSlider && m_musicSlider->getParent()) {
            auto world = m_musicSlider->getParent()->convertToWorldSpace(m_musicSlider->getPosition());
            sliderY = this->convertToNodeSpace(world).y;
        }

        float const bottom = 6.f;
        float const top = sliderY - 11.f;
        float wanted = static_cast<float>(Mod::get()->getSettingValue<double>("scale"));
        float fit = std::max((top - bottom) / BOX_H, .5f);
        float scale = std::min(wanted, fit);

        float x = winSize.width / 2 + static_cast<float>(Mod::get()->getSettingValue<int64_t>("offset-x"));
        float y = std::max((top + bottom) / 2, bottom + BOX_H * scale / 2)
            + static_cast<float>(Mod::get()->getSettingValue<int64_t>("offset-y"));

        widget->setScale(scale);
        widget->setPosition({x, y});
    }

    void onResume(CCObject* sender) {
        bool changed = false;
        auto playLayer = PlayLayer::get();
        if (
            m_fields->hasWidget && playLayer && playLayer->m_level &&
            Mod::get()->getSettingValue<bool>("restart-on-change")
        ) {
            changed = audioSnapshot(playLayer->m_level) != m_fields->snapshot;
        }

        // Despues de esta llamada el menu de pausa ya no existe
        PauseLayer::onResume(sender);

        if (changed) {
            FMODAudioEngine::sharedEngine()->stopAllMusic(true);
            playLayer->prepareMusic(false);
            playLayer->resetLevel();
        }
    }
};
