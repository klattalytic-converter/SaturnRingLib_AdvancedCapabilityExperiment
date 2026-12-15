#pragma once

#include <srl.hpp>

extern "C"
{
#include <truemotion/tm_player.h>
}

namespace TrueMotion
{
    /** @brief Playback settings
     */
    struct Settings
    {
        /** @brief Movie buffer in HWRAM, in bytes (the library raises anything below 128 KB to 128 KB)
         */
        int32_t BufferSize = 256 * 1024;

        /** @brief Bytes read before playback starts
         */
        int32_t Preload = 128 * 1024;

        /** @brief SGL sound driver PCM stream (0..7)
         */
        int32_t PcmStream = TRUEMOTION_PCM_STREAM;

        /** @brief Sound RAM offset of the PCM ring (uses TM_PCM_RING_BYTES)
         */
        uint32_t PcmRingOffset = TRUEMOTION_PCM_RING;

        /** @brief PCM level (0..7)
         */
        int32_t PcmLevel = 7;

        /** @brief PCM pan (SGL driver pan value)
         */
        int32_t PcmPan = 0;

        /** @brief Number of VDP1 textures to decode into (1 or 2)
         */
        int32_t Buffers = 2;
    };

    /** @brief TrueMotion S movie player (one instance at a time)
     */
    class Player
    {
    private:
        inline static bool inUse = false;

        bool owner = false;
        bool hasTextureHeapMark = false;
        uint16_t textureHeapMark = 0;
        int32_t textures[TM_MAX_TARGETS] = { -1, -1 };
        int32_t textureCount = 0;
        int32_t lastError = TM_OK;
        uint32_t width = 0;
        uint32_t height = 0;

        // the texture heap is a stack: rewind to our mark only if our textures are still on top
        void ReleaseTextures()
        {
            if (this->hasTextureHeapMark && this->textureCount > 0 &&
                SRL::VDP1::GetTextureCount() == this->textures[this->textureCount - 1] + 1)
            {
                SRL::VDP1::ResetTextureHeap(this->textureHeapMark);
            }

            this->textures[0] = this->textures[1] = -1;
            this->textureCount = 0;
            this->hasTextureHeapMark = false;
        }

    public:
        Player() = default;
        Player(const Player&) = delete;
        Player& operator=(const Player&) = delete;

        ~Player()
        {
            this->Close();
        }

        /** @brief Open a movie and start playback
         * @param fileName File name on the disc, '\' or '/' separated, a leading separator starts at the root
         * @param settings Playback settings
         * @return true when playback started
         */
        bool Open(const char* fileName, const Settings& settings = Settings())
        {
            this->Close();

            if (Player::inUse)
            {
                this->lastError = TM_ERR_STATE;
                return false;
            }

            TmConfig config;
            tm_default_config(&config);
            config.bufferSize = settings.BufferSize;
            config.preload = settings.Preload;
            config.pcmStream = settings.PcmStream;
            config.pcmRingOffset = settings.PcmRingOffset;
            config.pcmLevel = settings.PcmLevel;
            config.pcmPan = settings.PcmPan;

            tm_srl_attach_vblank();

            this->lastError = tm_open(fileName, &config, &this->width, &this->height);

            if (this->lastError != TM_OK)
            {
                return false;
            }

            Player::inUse = true;
            this->owner = true;

            const uint16_t pitch = (this->width + 7) & ~7;
            const int32_t wanted = settings.Buffers > 1 ? 2 : 1;
            void* targets[TM_MAX_TARGETS] = { nullptr, nullptr };

            this->textureHeapMark = SRL::VDP1::GetTextureCount();
            this->hasTextureHeapMark = true;

            for (int32_t index = 0; index < wanted; index++)
            {
                const int32_t texture = SRL::VDP1::TryAllocateTexture(pitch, this->height, SRL::CRAM::TextureColorMode::RGB555, 0);

                if (texture < 0)
                {
                    break;
                }

                this->textures[this->textureCount] = texture;
                targets[this->textureCount] = SRL::VDP1::Textures[texture].GetData();
                this->textureCount++;
            }

            if (this->textureCount == 0)
            {
                this->lastError = TM_ERR_NO_MEMORY;
                this->Close();
                return false;
            }

            this->lastError = tm_start(targets, this->textureCount, pitch, this->height);

            if (this->lastError != TM_OK)
            {
                this->Close();
                return false;
            }

            return true;
        }

        /** @brief Advance playback; call once per frame from the main loop
         */
        void Update()
        {
            if (this->owner)
            {
                tm_update();
            }
        }

        /** @brief Queue the current movie frame as a VDP1 sprite
         * @param location Sprite center and depth
         * @param scale Sprite scale
         * @return true when a sprite was queued
         */
        bool Draw(
            const SRL::Math::Types::Vector3D& location = SRL::Math::Types::Vector3D(0.0, 0.0, 500.0),
            const SRL::Math::Types::Vector2D& scale = SRL::Math::Types::Vector2D(1.0, 1.0)) const
        {
            if (!this->owner || this->textureCount == 0)
            {
                return false;
            }

            const int32_t target = tm_display_target();
            const int32_t texture = this->textures[target < this->textureCount ? target : 0];
            return SRL::Scene2D::DrawSprite(texture, location, scale, SRL::Scene2D::ZoomPoint::Center);
        }

        /** @brief Pause or resume (PCM restarts from the ring start on resume, as in the Duck player)
         * @param pause true to pause
         */
        void SetPaused(const bool pause)
        {
            if (this->owner)
            {
                tm_set_paused(pause ? 1 : 0);
            }
        }

        /** @brief Check whether the movie has ended
         * @return true after the last frame, or when nothing is open
         */
        bool IsFinished() const
        {
            return !this->owner || tm_state() == TM_STATE_FINISHED;
        }

        /** @brief Check whether a movie is open
         */
        bool IsOpen() const
        {
            return this->owner;
        }

        /** @brief Check whether the movie has an audio track
         */
        bool HasAudio() const
        {
            return this->owner && tm_has_audio() != 0;
        }

        /** @brief Index of the frame on screen
         */
        uint32_t GetFrame() const
        {
            return this->owner ? tm_frame() : 0;
        }

        /** @brief Movie frame size in pixels
         */
        SRL::Types::Resolution GetResolution() const
        {
            return SRL::Types::Resolution(this->width, this->height);
        }

        /** @brief Result of the last Open() (TmResult or a DKAVIFileOpen error code)
         */
        int32_t GetLastError() const
        {
            return this->lastError;
        }

        /** @brief Stop playback, free the movie buffers and the VDP1 textures
         */
        void Close()
        {
            if (!this->owner)
            {
                return;
            }

            tm_close();
            this->ReleaseTextures();
            this->owner = false;
            Player::inUse = false;
        }
    };
}
