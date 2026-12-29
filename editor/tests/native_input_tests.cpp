#include "triforge/native_input.hpp"
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
using namespace engine;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(){
    ImGui::CreateContext();
    try{
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;io.ConfigInputTrickleEventQueue=false;
        unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        NativeInputAdapter a;auto frame=[](){ImGui::NewFrame();};
        Event move;move.type=EventType::MouseMove;move.x=123;move.y=234;a.feed(move,io);
        Event click;click.type=EventType::MouseButtonDown;click.button=MouseButton::Left;click.x=123;click.y=234;a.feed(click,io);
        Event kd;kd.type=EventType::KeyDown;kd.key=KeyCode::LeftShift;a.feed(kd,io);kd.key=KeyCode::A;a.feed(kd,io);
        a.feed(textInputEvent("A"),io);
        frame();CHECK(io.MousePos.x==123&&io.MousePos.y==234);CHECK(ImGui::IsMouseDown(0));CHECK(ImGui::IsKeyDown(ImGuiKey_A));CHECK(io.KeyShift);CHECK(io.InputQueueCharacters.Size==1&&io.InputQueueCharacters[0]=='A');ImGui::EndFrame();
        click.type=EventType::MouseButtonUp;a.feed(click,io);kd.type=EventType::KeyUp;kd.key=KeyCode::A;a.feed(kd,io);kd.key=KeyCode::LeftShift;a.feed(kd,io);
        frame();CHECK(!ImGui::IsMouseDown(0));CHECK(!ImGui::IsKeyDown(ImGuiKey_A));CHECK(!io.KeyShift);ImGui::EndFrame();
        // Composed text and keydown are independent. Slovak text and
        // punctuation must arrive once, despite physical A being pressed.
        kd.type=EventType::KeyDown;kd.key=KeyCode::A;a.feed(kd,io);
        a.feed(textInputEvent("Žltý kôň!"),io);
        a.feed(textInputEvent(std::string("\xc0\xaf",2)),io); // invalid overlong
        a.feed(textInputEvent(std::string("x\0y",3)),io); // embedded NUL
        frame();CHECK(io.InputQueueCharacters.Size==9);
        CHECK(io.InputQueueCharacters[0]==0x017d&&io.InputQueueCharacters[3]==0x00fd);
        CHECK(io.InputQueueCharacters[6]==0x00f4&&io.InputQueueCharacters[7]==0x0148&&io.InputQueueCharacters[8]=='!');
        ImGui::EndFrame();
        kd.type=EventType::KeyUp;a.feed(kd,io);
        Event wheel;wheel.type=EventType::MouseWheel;wheel.deltaY=2;a.feed(wheel,io);frame();CHECK(io.MouseWheel==2);ImGui::EndFrame();
        char name[128]={};
        ImVec2 min,max;
        auto widget=[&](){
            ImGui::NewFrame();ImGui::SetNextWindowPos({40,40},ImGuiCond_Always);
            ImGui::SetNextWindowSize({400,160},ImGuiCond_Always);
            ImGui::Begin("Text test");ImGui::InputText("Entity name",name,sizeof(name));
            min=ImGui::GetItemRectMin();max=ImGui::GetItemRectMax();
            ImGui::End();ImGui::Render();
        };
        widget();widget();
        Event focusClick;focusClick.type=EventType::MouseButtonDown;focusClick.button=MouseButton::Left;
        focusClick.x=(min.x+max.x)*.5f-30;focusClick.y=(min.y+max.y)*.5f;
        a.feed(focusClick,io);widget();focusClick.type=EventType::MouseButtonUp;a.feed(focusClick,io);widget();
        a.feed(textInputEvent("Žltý kôň!"),io);widget();
        CHECK(std::string(name)=="Žltý kôň!");
        std::cout<<"PASS native IO: mouse, buttons, modifiers, key release, UTF-8 Slovak/punctuation with no duplicate input, malformed text rejection, actual InputText widget, wheel\n";
        ImGui::DestroyContext();return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
