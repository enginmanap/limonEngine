//
// Created by Engin Manap on 2/12/2026.
//

#include "RenderMethods.h"
#include "BuiltInRenderMethods.hpp"

//one table for both, so a built-in can't be registered without plugins being refused its name
static const std::vector<std::pair<std::string, RenderMethodInterface::Registration>>& getBuiltInRegistrations() {
    static const std::vector<std::pair<std::string, RenderMethodInterface::Registration>> builtInRegistrations = {
            {BuiltInRenderMethods::TaggedObjects::NAME,       RenderMethodInterface::registration<BuiltInRenderMethods::TaggedObjects>()},
            {BuiltInRenderMethods::DirectionalShadows::NAME,  RenderMethodInterface::registration<BuiltInRenderMethods::DirectionalShadows>()},
            {BuiltInRenderMethods::PointShadows::NAME,        RenderMethodInterface::registration<BuiltInRenderMethods::PointShadows>()},
            {BuiltInRenderMethods::Quad::NAME,                RenderMethodInterface::registration<BuiltInRenderMethods::Quad>()},
            {BuiltInRenderMethods::WorldContentMethod<WorldContent::SKY>::NAME,                   RenderMethodInterface::registration<BuiltInRenderMethods::WorldContentMethod<WorldContent::SKY>>()},
            {BuiltInRenderMethods::WorldContentMethod<WorldContent::PARTICLE_EMITTERS>::NAME,     RenderMethodInterface::registration<BuiltInRenderMethods::WorldContentMethod<WorldContent::PARTICLE_EMITTERS>>()},
            {BuiltInRenderMethods::WorldContentMethod<WorldContent::GPU_PARTICLE_EMITTERS>::NAME, RenderMethodInterface::registration<BuiltInRenderMethods::WorldContentMethod<WorldContent::GPU_PARTICLE_EMITTERS>>()},
            {BuiltInRenderMethods::WorldContentMethod<WorldContent::GUI_IMAGES>::NAME,            RenderMethodInterface::registration<BuiltInRenderMethods::WorldContentMethod<WorldContent::GUI_IMAGES>>()},
            {BuiltInRenderMethods::WorldContentMethod<WorldContent::GUI_TEXTS>::NAME,             RenderMethodInterface::registration<BuiltInRenderMethods::WorldContentMethod<WorldContent::GUI_TEXTS>>()},
            {BuiltInRenderMethods::WorldContentMethod<WorldContent::DEBUG_INFORMATION>::NAME,     RenderMethodInterface::registration<BuiltInRenderMethods::WorldContentMethod<WorldContent::DEBUG_INFORMATION>>()},
            {BuiltInRenderMethods::WorldContentMethod<WorldContent::EDITOR>::NAME,                RenderMethodInterface::registration<BuiltInRenderMethods::WorldContentMethod<WorldContent::EDITOR>>()},
    };
    return builtInRegistrations;
}

static bool registerBuiltInRenderMethods() {
    for (const std::pair<std::string, RenderMethodInterface::Registration> &builtInRegistration : getBuiltInRegistrations()) {
        RenderMethodInterface::registerDynamicRenderMethod(builtInRegistration.first, builtInRegistration.second);
    }
    return true;
}

static const bool builtInRenderMethodsRegistered [[gnu::unused]] = registerBuiltInRenderMethods();

bool RenderMethods::isBuiltInRenderMethodName(const std::string &methodName) {
    for (const std::string &unregisteredName : getUnregisteredRenderMethodNames()) {
        if (unregisteredName == methodName) {
            return true;
        }
    }
    for (const std::pair<std::string, RenderMethodInterface::Registration> &builtInRegistration : getBuiltInRegistrations()) {
        if (builtInRegistration.first == methodName) {
            return true;
        }
    }
    return false;
}
