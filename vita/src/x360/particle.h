// Particle + ParticleSystem (D360 Particle.cs, ParticleSystem.cs): dig dust, "Game Saved"/"Game Loaded" text, item
// pickup text. Every constructor draws 3 values from Minor.rnd (lifetime, velocity X, velocity Y), as the C#.
#pragma once
#include <string>
#include <vector>
#include "x360/obj.h"
#include "x360/world.h"
#include <xna/sprite_batch.h>
#include <xna/sprite_font.h>
#include <xna/texture.h>

namespace x360 {

enum PARTICLE_REACTION { PR_NONE = 0, PR_DELETE = 1, PR_BOUNCE = 2, PR_SLIDE = 4 };

class Particle : public Obj {
public:
    // Text particle (Particle.cs ctor 2).
    Particle(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife, int maxLife,
             PARTICLE_REACTION reaction, const std::string& message, xna::Color colour);
    // Texture particle with bounce energy (ctor 4, the dig dust).
    Particle(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife, int maxLife,
             PARTICLE_REACTION reaction, const xna::Texture2D* texture, xna::Color colour, float bounceEnergy);
    using Obj::update;
    void update(float deltaTime, World* world);
    void draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) override;
    bool getDeleteMe() const { return deleteMe_; }
    bool useString = false;

    static const xna::SpriteFont* font;  // Minor.guiFonts[getFontSize(16)]

private:
    void init(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife, int maxLife,
              PARTICLE_REACTION reaction);
    int lifeTime_ = 0;
    xna::Vector2 gravity_;
    const xna::Texture2D* texture_ = nullptr;
    PARTICLE_REACTION hitReaction_ = PR_NONE;
    bool deleteMe_ = false;
    xna::Color colour_;
    float bounceEnergy_ = 0.0f;
    std::string message_;
};

class ParticleSystem : public ParticleSink {
public:
    static const int kMaxParticles = 1024;
    void addParticle(const Particle& p) {
        if ((int)particles_.size() < kMaxParticles) particles_.push_back(p);
    }
    void update(float deltaTime, World* world);
    void draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize);
    int count() const { return (int)particles_.size(); }
    void clear() { particles_.clear(); }
    // World.dig's dust (World.cs 1337/1349): the 4th Particle ctor with World.dirtParticleTexture.
    void addDigParticle(const DigParticle& p) override;
    static const xna::Texture2D* dirtParticleTexture;

private:
    std::vector<Particle> particles_;
};

}  // namespace x360
