#pragma once
// ============================================================
// A PICTURE ALREADY LOADED IS NOT SENT AGAIN
//
// The engine throws its textures away whenever it sends a page again: FFVIII_EFIGS.dll+0x155CB30 deletes the page's
// names (+0x1569660), then makes a new name for each palette (+0x1569160) and sends it (+0x1573E90). A battle stage
// with an animated page sends every page of the stage that way every second or third picture: the parade's car (stage
// 147) is 11 textures of 2048x2048, 60 MB, for one 16x32 piece that changed, and the driver took about 40 ms of the
// game's thread for them.
//
// The texture that holds a picture stays loaded while the picture is in use. When the engine deletes it, it is only set
// aside; when the engine sends the same picture again, it is given back in the place of the new, empty texture. The
// engine keeps the name it finds in its own stack after the upload (+0x1573FA1), so it uses whichever it is given.
//
// Pure logic: the caller makes the GL calls. tests/demaster_logic_tests.cpp.
// ============================================================
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <vector>

namespace demaster {
class KeptTextures {
public:
    // The texture that holds `picture`, in the engine's hands once more; 0 when none does.
    uint32_t Give(const void* context, uint64_t picture) {
        const std::lock_guard lock(lock_);
        if (context != context_ || !picture) return 0;
        for (auto& texture : textures_)
            if (texture.picture == picture) {
                ++texture.held;
                return texture.name;
            }
        return 0;
    }
    // `name` was filled with `picture` and is in the engine's hands once.
    void Keep(const void* context, uint64_t picture, uint32_t name) {
        if (!context || !picture || !name) return;
        const std::lock_guard lock(lock_);
        if (context != context_) {   // the textures of another context are not this one's; the engine deletes them as before
            textures_.clear();
            context_ = context;
        }
        textures_.push_back({picture, name, 1});
    }
    // Whether the engine's deletion of `name` now would leave it loaded, to be given back.
    bool Stays(const void* context, uint32_t name) const {
        const std::lock_guard lock(lock_);
        const auto texture = Find(name);
        return texture != textures_.end() && context == context_ && texture->picture && texture->held;
    }
    // The engine deletes `name`. True: it stays loaded, nothing is to be deleted. False: the deletion is to happen.
    bool Returned(const void* context, uint32_t name) {
        const std::lock_guard lock(lock_);
        const auto texture = Find(name);
        if (texture == textures_.end()) return false;
        // Another context's texture of the same number, or a deletion by someone who was not given it: it is not held
        // back, and what is known of the number no longer holds.
        if (context != context_ || !texture->held) {
            textures_.erase(texture);
            return false;
        }
        --texture->held;
        if (texture->picture || texture->held) return true;
        textures_.erase(texture);   // dropped while the engine had it, and this was the last one
        return false;
    }
    // `picture` will not be sent again. The names to delete now; one the engine still has goes with its own deletion.
    std::vector<uint32_t> Drop(const void* context, uint64_t picture) {
        return DropWhere(context, [picture](const Texture& texture) { return texture.picture == picture; });
    }
    std::vector<uint32_t> DropAll(const void* context) {
        return DropWhere(context, [](const Texture&) { return true; });
    }
    // `name` is not the texture that was kept (it is gone, or GL has just given its number to another).
    void Lose(uint32_t name) {
        const std::lock_guard lock(lock_);
        const auto texture = Find(name);
        if (texture != textures_.end()) textures_.erase(texture);
    }
    // The context was deleted, and its textures with it.
    void Forget(const void* context) {
        const std::lock_guard lock(lock_);
        if (context != context_) return;
        textures_.clear();
        context_ = nullptr;
    }

private:
    struct Texture {
        uint64_t picture;   // 0: dropped
        uint32_t name;
        uint32_t held;      // how many of the engine's textures it is now
    };
    std::vector<Texture>::const_iterator Find(uint32_t name) const {
        return std::find_if(textures_.begin(), textures_.end(), [name](const Texture& texture) { return texture.name == name; });
    }
    std::vector<Texture>::iterator Find(uint32_t name) {
        return std::find_if(textures_.begin(), textures_.end(), [name](const Texture& texture) { return texture.name == name; });
    }
    template <class Which> std::vector<uint32_t> DropWhere(const void* context, Which&& which) {
        const std::lock_guard lock(lock_);
        std::vector<uint32_t> free;
        if (context != context_) return free;
        for (auto& texture : textures_)
            if (texture.picture && which(texture)) {
                texture.picture = 0;
                if (!texture.held) free.push_back(texture.name);
            }
        std::erase_if(textures_, [](const Texture& texture) { return !texture.picture && !texture.held; });
        return free;
    }

    mutable std::mutex lock_;   // glDeleteTextures comes from every thread with a context of its own
    std::vector<Texture> textures_;
    const void* context_ = nullptr;
};

// One page the engine sends into its new, empty texture `fresh` (the one bound): the texture it is to use, filled now or
// already loaded with this picture. `gl`: Alive(name), Bind(name), Delete(name) and Upload() (into the one bound).
template <class Gl>
uint32_t SendPicture(KeptTextures& kept, const void* context, uint64_t picture, uint32_t fresh, Gl&& gl) {
    kept.Lose(fresh);   // a number GL gives out now is no texture kept
    if (const uint32_t loaded = kept.Give(context, picture)) {
        if (gl.Alive(loaded)) {
            gl.Bind(loaded);
            gl.Delete(fresh);
            return loaded;
        }
        kept.Lose(loaded);
    }
    gl.Upload();
    kept.Keep(context, picture, fresh);
    return fresh;
}
}
