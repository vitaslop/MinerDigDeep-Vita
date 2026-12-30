// Hand port of D360 Particle.cs / ParticleSystem.cs.
#include <utility>
#include "x360/particle.h"
#include "x360/devtune.h"

namespace x360 {

const xna::SpriteFont* Particle::font = nullptr;
const xna::Texture2D* ParticleSystem::dirtParticleTexture = nullptr;

void Particle::init(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife,
                    int maxLife, PARTICLE_REACTION reaction) {
    lifeTime_ = minLife;
    lifeTime_ += (int)((double)(maxLife - minLife) * rnd.NextDouble());
    size /= 4.0f;
    position = pos;
    gravity_ = gravity;
    hitReaction_ = reaction;
    deleteMe_ = false;
    xna::Vector2 val = maxVel - minVel;
    velocity = minVel;
    velocity.X += val.X * (float)rnd.NextDouble();
    velocity.Y += val.Y * (float)rnd.NextDouble();
}

Particle::Particle(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife,
                   int maxLife, PARTICLE_REACTION reaction, const std::string& message, xna::Color colour)
    : colour_(colour), message_(message) {
    init(pos, minVel, maxVel, gravity, minLife, maxLife, reaction);
    useString = true;
}

Particle::Particle(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife,
                   int maxLife, PARTICLE_REACTION reaction, const xna::Texture2D* texture, xna::Color colour,
                   float bounceEnergy)
    : texture_(texture), colour_(colour), bounceEnergy_(bounceEnergy) {
    init(pos, minVel, maxVel, gravity, minLife, maxLife, reaction);
    useString = false;  // C# leaves the field at its default (false)
}

void Particle::update(float deltaTime, World* world) {
    float num = 1000.0f * deltaTime;
    lifeTime_ -= (int)(g_dev.plife == 1.0f ? num : num / g_dev.plife);  // GAME: dev particle lifetime scale
    if (lifeTime_ <= 0) {
        deleteMe_ = true;
        return;
    }
    velocity.Y += gravity_.Y * g_dev.pgrav * deltaTime;  // GAME: dev particle gravity scale
    position.X += velocity.X * deltaTime;
    position.Y += velocity.Y * deltaTime;
    if (hitReaction_ == PR_NONE) {
        if (!world) {
            float a = (float)lifeTime_ / 300.0f * 255.0f;
            if (a > 255.0f) a = 255.0f;
            if (a < 0.0f) a = 0.0f;
            colour_.A = (uint8_t)a;
        }
        return;
    }
    bool flag = false;
    if ((hitReaction_ & PR_BOUNCE) && world && world->objectMapSolidCollisionBounce(*this, deltaTime)) {
        velocity *= bounceEnergy_;
        flag = true;
    }
    if ((hitReaction_ & PR_SLIDE) && world && world->objectMapSolidCollision(*this, deltaTime)) flag = true;
    if (flag && (hitReaction_ & PR_DELETE)) deleteMe_ = true;
}

void Particle::draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) {
    (void)cameraSize;
    xna::Rectangle val((int)(position.X - camera.X), (int)(position.Y - camera.Y), (int)size.X, (int)size.Y);
    if (useString) {
        if (font) sb.DrawString(font, message_, xna::Vector2((float)val.X, (float)val.Y), colour_);
    } else if (texture_) {
        sb.Draw(texture_, val, colour_);
    }
}

void ParticleSystem::update(float deltaTime, World* world) {
    if (compactUpdates) {  // perf2 item 3: Particle::update changes only the particle itself, so one compaction pass is exact
        size_t keep = 0;
        for (size_t i = 0; i < particles_.size(); i++) {
            particles_[i].update(deltaTime, world);
            if (!world) particles_[i].velocity.X *= 0.98f;
            if (particles_[i].getDeleteMe()) continue;
            if (keep != i) particles_[keep] = std::move(particles_[i]);
            keep++;
        }
        particles_.erase(particles_.begin() + (long)keep, particles_.end());
        return;
    }
    for (size_t i = 0; i < particles_.size(); i++) {
        particles_[i].update(deltaTime, world);
        if (!world) particles_[i].velocity.X *= 0.98f;
        if (particles_[i].getDeleteMe()) {
            particles_.erase(particles_.begin() + (long)i);
            i--;
        }
    }
}

void ParticleSystem::draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) {
    for (size_t i = 0; i < particles_.size(); i++) particles_[i].draw(sb, camera, cameraSize);
}

void ParticleSystem::addDigParticle(const DigParticle& p) {
    static float acc = 0.0f;  // GAME: dev particle-count scale (1.0 = exactly one per request)
    acc += g_dev.pcount;
    while (acc >= 1.0f) {
        acc -= 1.0f;
        addParticle(Particle(p.position, p.minVelocity, p.maxVelocity, p.gravity, p.minLifeTime, p.maxLifeTime,
                             (PARTICLE_REACTION)p.hitReaction, dirtParticleTexture, p.colour, p.bounceEnergy));
    }
}

}  // namespace x360
