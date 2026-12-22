#pragma once
#include "npc/panel.hpp"
struct GLFWwindow;

namespace relay {
class Radio {
public:
    Radio(GLFWwindow* window,bool interactive);
    ~Radio();
    Radio(const Radio&)=delete;
    Radio& operator=(const Radio&)=delete;
    float begin(Game& game,int width);
    void finish(Game& game,bool& paused);
    bool visible{};
    npc::Panel panel;
private:
    float width_{};
};
} // namespace relay
