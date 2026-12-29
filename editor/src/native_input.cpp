#include "triforge/native_input.hpp"
namespace triforge::editor {
namespace {
ImGuiKey key(engine::KeyCode k){
    using K=engine::KeyCode;auto v=static_cast<int>(k);
    if(k>=K::A&&k<=K::Z)return static_cast<ImGuiKey>(ImGuiKey_A+v-static_cast<int>(K::A));
    if(k>=K::Num0&&k<=K::Num9)return static_cast<ImGuiKey>(ImGuiKey_0+v-static_cast<int>(K::Num0));
    if(k>=K::F1&&k<=K::F12)return static_cast<ImGuiKey>(ImGuiKey_F1+v-static_cast<int>(K::F1));
    switch(k){
        case K::Escape:return ImGuiKey_Escape;case K::Space:return ImGuiKey_Space;case K::Enter:return ImGuiKey_Enter;
        case K::Tab:return ImGuiKey_Tab;case K::Backspace:return ImGuiKey_Backspace;
        case K::LeftShift:return ImGuiKey_LeftShift;case K::RightShift:return ImGuiKey_RightShift;
        case K::LeftControl:return ImGuiKey_LeftCtrl;case K::RightControl:return ImGuiKey_RightCtrl;
        case K::LeftAlt:return ImGuiKey_LeftAlt;case K::RightAlt:return ImGuiKey_RightAlt;
        case K::ArrowLeft:return ImGuiKey_LeftArrow;case K::ArrowRight:return ImGuiKey_RightArrow;
        case K::ArrowUp:return ImGuiKey_UpArrow;case K::ArrowDown:return ImGuiKey_DownArrow;
        default:return ImGuiKey_None;
    }
}
}
void NativeInputAdapter::feed(const engine::Event& e,ImGuiIO& io){
    using E=engine::EventType;using K=engine::KeyCode;
    if(e.type==E::KeyDown||e.type==E::KeyUp){
        bool down=e.type==E::KeyDown;
        switch(e.key){
            case K::LeftShift:shiftLeft_=down;break;case K::RightShift:shiftRight_=down;break;
            case K::LeftControl:ctrlLeft_=down;break;case K::RightControl:ctrlRight_=down;break;
            case K::LeftAlt:altLeft_=down;break;case K::RightAlt:altRight_=down;break;
            default:break;
        }
        io.AddKeyEvent(ImGuiMod_Shift,shiftLeft_||shiftRight_);io.AddKeyEvent(ImGuiMod_Ctrl,ctrlLeft_||ctrlRight_);io.AddKeyEvent(ImGuiMod_Alt,altLeft_||altRight_);
        if(auto k=key(e.key);k!=ImGuiKey_None)io.AddKeyEvent(k,down);
        // Key events drive shortcuts/navigation; the platform's composed UTF-8
        // text event is the single source of characters, including repeats.
    }else if(e.type==E::TextInput){
        if(!e.text.empty()&&e.text.find('\0')==std::string::npos&&engine::isValidUtf8(e.text))
            io.AddInputCharactersUTF8(e.text.c_str());
    }else if(e.type==E::MouseMove){io.AddMousePosEvent(e.x,e.y);}
    else if(e.type==E::MouseButtonDown||e.type==E::MouseButtonUp){
        auto b=static_cast<int>(e.button);if(b>=0&&b<5){io.AddMousePosEvent(e.x,e.y);io.AddMouseButtonEvent(b,e.type==E::MouseButtonDown);}
    }else if(e.type==E::MouseWheel){io.AddMouseWheelEvent(e.deltaX,e.deltaY);}
    else if(e.type==E::WindowFocusLost||e.type==E::WindowFocusGained){
        const bool focused=e.type==E::WindowFocusGained;
        if(!focused){
            shiftLeft_=shiftRight_=ctrlLeft_=ctrlRight_=altLeft_=altRight_=false;touch_.reset();
            io.AddKeyEvent(ImGuiMod_Shift,false);io.AddKeyEvent(ImGuiMod_Ctrl,false);io.AddKeyEvent(ImGuiMod_Alt,false);
        }
        io.AddFocusEvent(focused);
    }else if(e.type==E::TouchDown&&!touch_){
        touch_=e.touchId;io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);io.AddMousePosEvent(e.x,e.y);io.AddMouseButtonEvent(0,true);
    }else if((e.type==E::TouchMove||e.type==E::TouchUp)&&touch_&&*touch_==e.touchId){
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);io.AddMousePosEvent(e.x,e.y);
        if(e.type==E::TouchUp){io.AddMouseButtonEvent(0,false);touch_.reset();}
    }
}
}
