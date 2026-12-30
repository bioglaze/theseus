// Theseus engine editor
// Author: Timo Wiren
// Modified: 2026-11-19
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "window.h"
#include "imgui.h"
#include "vec3.h"
#include "transform.h"

#if _WIN32
#include <Windows.h>
#endif

double GetMilliseconds();

void InitSceneView( unsigned width, unsigned height, int uiScale, bool flipSprites );
void RenderSceneView( float gridStep );
unsigned SceneViewGetCameraIndex();
void SelectObject( unsigned x, unsigned y );
bool SelectGizmo( unsigned x, unsigned y );
void DeleteSelectedObject();
void SceneMouseMove( float x, float y, float dx, float dy, bool isLeftMouseDown );
void SceneMoveSelection( Vec3 amount );
void SceneViewDuplicate();
void UnselectGizmo();

struct InputState
{
    int x = 0;
    int y = 0;
    float deltaX = 0;
    float deltaY = 0;
    int lastMouseX = 0;
    int lastMouseY = 0;
    Vec3 moveDir;
    Vec3 gamepadMoveDir;
    float wheelMove = 0;
    bool isMiddleMouseDown = false;
    bool isRightMouseDown = false;
    bool isLeftMouseDown = false;
    float gridStep = 1;
    bool isMovingGizmo = false;
};

#if _WIN32
void GetOpenPath( char* path, const char* extension )
{
    OPENFILENAME ofn = {};
    TCHAR szFile[ 260 ] = {};

    ofn.lStructSize = sizeof( ofn );
    ofn.hwndOwner = GetActiveWindow();
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof( szFile );
    if (strstr( extension, "t3d" ))
    {
        ofn.lpstrFilter = "Theseus Mesh (.t3d)\0*.t3d\0All\0*.*\0";
    }
    else if (strstr( extension, "tscene" ))
    {
        ofn.lpstrFilter = "Scene\0*.tscene\0All\0*.*\0";
    }
    else if (strstr( extension, "wav" ))
    {
        ofn.lpstrFilter = "Audio\0*.wav\0All\0*.*\0";
    }
    else if (strstr( extension, "usda" ))
    {
        ofn.lpstrFilter = "USDA\0*.usda\0All\0*.*\0";
    }

    ofn.nFilterIndex = 1;
    ofn.lpstrFileTitle = nullptr;
    ofn.nMaxFileTitle = 0;
    ofn.lpstrInitialDir = nullptr;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileName( &ofn ) != FALSE)
    {
        strncpy( path, ofn.lpstrFile, 280 ); // 280 comes from sceneview.cpp: openFilePath
    }
}

void GetSavePath( char* path, const char* extension )
{
    OPENFILENAME ofn = {};
    TCHAR szFile[ 260 ] = {};

    ofn.lStructSize = sizeof( ofn );
    ofn.hwndOwner = GetActiveWindow();
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof( szFile );
    if (strstr( extension, "t3d" ))
    {
        ofn.lpstrFilter = "Theseus Mesh (.t3d)\0*.t3d\0All\0*.*\0";
    }
    else if (strstr( extension, "tscene" ))
    {
        ofn.lpstrFilter = "Scene\0*.tscene\0All\0*.*\0";
    }
    else if (strstr( extension, "wav" ))
    {
        ofn.lpstrFilter = "Audio\0*.wav\0All\0*.*\0";
    }
    else if (strstr( extension, "usda" ))
    {
        ofn.lpstrFilter = "USDA\0*.usda\0All\0*.*\0";
    }

    ofn.lpstrDefExt = extension;
    ofn.nFilterIndex = 1;
    ofn.lpstrFileTitle = nullptr;
    ofn.nMaxFileTitle = 0;
    ofn.lpstrInitialDir = nullptr;
    ofn.Flags = OFN_NOCHANGEDIR | OFN_OVERWRITEPROMPT;

    if (GetSaveFileName( &ofn ) != FALSE)
    {
        strncpy( path, ofn.lpstrFile, 280 ); // 280 comes from sceneview.cpp: openFilePath
    }
}
#elif API_VULKAN
void GetOpenPath( char* path, const char* extension )
{
    FILE* f = nullptr;

    if (strstr( extension, "tscene" ))
    {
        f = popen( "zenity --file-selection --file-filter=*.tscene --title \"Load .tscene file\"", "r" );
    }
    else if (strstr( extension, "t3d" ))
    {
        f = popen( "zenity --file-selection --file-filter=*.t3d --title \"Load .t3d file\"", "r" );
    }
    else if (strstr( extension, "wav" ))
    {
        f = popen( "zenity --file-selection --file-filter=*.wav --title \"Load .wav file\"", "r" );
    }
    else if (strstr( extension, "usda" ))
    {
        f = popen( "zenity --file-selection --file-filter=*.usda --title \"Load .usda file\"", "r" );
    }
    else
    {
        f = popen( "zenity --file-selection --title \"Load .scene or .t3d file\"", "r" );
    }

    if (!f)
    {
        printf( "Failed to open file with zenity!\n" );
        return;
    }
    
    fgets( path, 280, f );

    if (strlen( path ) > 0)
    {
        path[ strlen( path ) - 1 ] = 0;
    }

    pclose( f );
}

void GetSavePath( char* path, const char* extension )
{
    FILE* f = popen( "zenity --file-selection --save --title \"Save file\"", "r" );

    if (!f)
    {
        printf( "Failed to open file with zenity!\n" );
        return;
    }

    fgets( path, 260, f );
    
    if (strlen( path ) > 0)
    {
        path[ strlen( path ) - 1 ] = 0;
    }

    pclose( f );
}
#endif

InputState inputParams;

bool HandleInput( unsigned /*width*/, unsigned /*height*/, double dt )
{
    constexpr float cameraSpeed = 0.06f;
    
    ImGuiIO& io = ImGui::GetIO();

    tePushWindowEvents();

    teWindowEvent* events = teGetWindowEvents();

    for (unsigned i = 0; i < teGetWindowEventCount(); ++i)
    {
        const teWindowEvent& event = events[ i ];

        if ((event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Escape) || event.type == teWindowEvent::Type::Close)
        {
            return false;
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Space)
        {
            io.AddInputCharacter( ' ' );
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Up)
        {
            if (!io.WantCaptureKeyboard)
            {
                SceneMoveSelection( { 0, inputParams.gridStep, 0 } );
            }
            io.AddKeyEvent( ImGuiKey::ImGuiKey_UpArrow, true );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Up)
            io.AddKeyEvent( ImGuiKey::ImGuiKey_UpArrow, false );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Down)
        {
            if (!io.WantCaptureKeyboard)
            {
                SceneMoveSelection( { 0, -inputParams.gridStep, 0 } );
            }
            io.AddKeyEvent( ImGuiKey::ImGuiKey_DownArrow, true );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Down)
            io.AddKeyEvent( ImGuiKey::ImGuiKey_DownArrow, false );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Left)
        {
            if (!io.WantCaptureKeyboard)
            {
                SceneMoveSelection( { -inputParams.gridStep, 0, 0 } );
            }
            io.AddKeyEvent( ImGuiKey::ImGuiKey_LeftArrow, true );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Left)
            io.AddKeyEvent( ImGuiKey::ImGuiKey_LeftArrow, false );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Right)
        {
            if (!io.WantCaptureKeyboard)
            {
                SceneMoveSelection( { inputParams.gridStep, 0, 0 } );
            }

            io.AddKeyEvent( ImGuiKey::ImGuiKey_RightArrow, true );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Right)
            io.AddKeyEvent( ImGuiKey::ImGuiKey_RightArrow, false );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Backspace)
            io.AddKeyEvent( ImGuiKey::ImGuiKey_Backspace, true );
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Backspace)
        {
#if API_METAL
            if (!io.WantCaptureKeyboard)
            {
                DeleteSelectedObject();
                continue;
            }
#endif
            io.AddKeyEvent( ImGuiKey::ImGuiKey_Backspace, false );
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Tab)
            io.AddKeyEvent( ImGuiKey::ImGuiKey_Tab, true );
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Tab)
            io.AddKeyEvent( ImGuiKey::ImGuiKey_Tab, false );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Delete)
        {
            if (!io.WantCaptureKeyboard)
            {
                DeleteSelectedObject();
                continue;
            }
            io.AddKeyEvent( ImGuiKey::ImGuiKey_Delete, true );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Delete)
        {
            io.AddKeyEvent( ImGuiKey::ImGuiKey_Delete, false );
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N0)
            io.AddInputCharacter( '0' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N1)
            io.AddInputCharacter( '1' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N2)
            io.AddInputCharacter( '2' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N3)
            io.AddInputCharacter( '3' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N4)
            io.AddInputCharacter( '4' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N5)
            io.AddInputCharacter( '5' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N6)
            io.AddInputCharacter( '6' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N7)
            io.AddInputCharacter( '7' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N8)
            io.AddInputCharacter( '8' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N9)
            io.AddInputCharacter( '9' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::B)
            io.AddInputCharacter( 'b' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::C)
            io.AddInputCharacter( 'c' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::F)
            io.AddInputCharacter( 'f' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::G)
            io.AddInputCharacter( 'g' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::H)
            io.AddInputCharacter( 'h' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::I)
            io.AddInputCharacter( 'i' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::J)
            io.AddInputCharacter( 'j' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::K)
            io.AddInputCharacter( 'k' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::L)
            io.AddInputCharacter( 'l' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::M)
            io.AddInputCharacter( 'm' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::N)
            io.AddInputCharacter( 'n' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::O)
            io.AddInputCharacter( 'o' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::P)
            io.AddInputCharacter( 'p' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::R)
            io.AddInputCharacter( 'r' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Dot)
            io.AddInputCharacter( '.' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::PageUp)
        {
            if (!io.WantCaptureKeyboard)
            {
                SceneMoveSelection( { 0, inputParams.gridStep, 0 } );
            }

            io.AddKeyEvent( ImGuiKey::ImGuiKey_PageUp, true );
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::PageDown)
        {
            if (!io.WantCaptureKeyboard)
            {
                SceneMoveSelection( { 0, -inputParams.gridStep, 0 } );
            }

            io.AddKeyEvent( ImGuiKey::ImGuiKey_PageDown, true );
        }
        else if (event.type == teWindowEvent::Type::KeyDown && (event.keyCode == teWindowEvent::KeyCode::Minus || event.keyCode == teWindowEvent::KeyCode::NumpadMinus))
        {
            if (!io.WantCaptureKeyboard)
            {
                --inputParams.gridStep;
                
                if (inputParams.gridStep < 1)
                {
                    inputParams.gridStep = 1;
                }
            }
            
            io.AddInputCharacter( '-' );
        }
        else if (event.type == teWindowEvent::Type::KeyDown && (event.keyCode == teWindowEvent::KeyCode::Plus || event.keyCode == teWindowEvent::KeyCode::NumpadPlus))
        {
            if (!io.WantCaptureKeyboard)
            {
                ++inputParams.gridStep;

                if (inputParams.gridStep > 5)
                {
                    inputParams.gridStep = 5;
                }
            }
            
            io.AddInputCharacter( '+' );
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Comma)
            io.AddInputCharacter( ',' );
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::S)
            inputParams.moveDir.z = 0;
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::T)
            io.AddInputCharacter( 't' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::U)
            io.AddInputCharacter( 'u' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::V)
            io.AddInputCharacter( 'v' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::X)
            io.AddInputCharacter( 'x' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Y)
            io.AddInputCharacter( 'y' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Z)
            io.AddInputCharacter( 'z' );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Less)
            io.AddInputCharacter( '<' );
        //else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::AE)
        //    io.AddInputCharactersUTF8( "ä" );
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::S)
        {
            if (!io.WantCaptureKeyboard)
                inputParams.moveDir.z = -cameraSpeed;
            io.AddInputCharacter( 's' );
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::W)
        {
            if (!io.WantCaptureKeyboard)
                inputParams.moveDir.z = cameraSpeed;
            io.AddInputCharacter( 'w' );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::W)
            inputParams.moveDir.z = 0;
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::A)
        {
            if (!io.WantCaptureKeyboard)
                inputParams.moveDir.x = -cameraSpeed;
            io.AddInputCharacter( 'a' );            
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::A)
            inputParams.moveDir.x = 0;
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::D)
        {
            if (!io.WantCaptureKeyboard && (event.keyModifiers & (unsigned)teWindowEvent::KeyModifier::Control))
            {
                SceneViewDuplicate();
            }
            else if (!io.WantCaptureKeyboard)
                inputParams.moveDir.x = cameraSpeed;
            io.AddInputCharacter( 'd' );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::D)
        {
            inputParams.moveDir.x = 0;
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::Q)
        {
            if (!io.WantCaptureKeyboard)
                inputParams.moveDir.y = -cameraSpeed;
            io.AddInputCharacter( 'q' );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::Q)
        {
            inputParams.moveDir.y = 0;
        }
        else if (event.type == teWindowEvent::Type::KeyDown && event.keyCode == teWindowEvent::KeyCode::E)
        {
            if (!io.WantCaptureKeyboard)
                inputParams.moveDir.y = cameraSpeed;
            io.AddInputCharacter( 'e' );
        }
        else if (event.type == teWindowEvent::Type::KeyUp && event.keyCode == teWindowEvent::KeyCode::E)
        {
            inputParams.moveDir.y = 0;
        }
        else if (event.type == teWindowEvent::Type::FocusLoss)
        {
            inputParams.moveDir = Vec3( 0, 0, 0 );
        }
        else if (event.type == teWindowEvent::Type::GamePadButtonA)
        {
            printf("gamepad button a\n");
        }
        else if (event.type == teWindowEvent::Type::GamePadLeftThumbState)
        {
            inputParams.gamepadMoveDir.z = event.gamePadThumbY;
            inputParams.gamepadMoveDir.x = event.gamePadThumbX;
        }
        else if (event.type == teWindowEvent::Type::GamePadRightThumbState)
        {
            teTransformOffsetRotate( SceneViewGetCameraIndex(), Vec3( 0, 1, 0 ), -event.gamePadThumbX / 50.0f * (float)dt );
            teTransformOffsetRotate( SceneViewGetCameraIndex(), Vec3( 1, 0, 0 ), event.gamePadThumbY / 50.0f * (float)dt );
        }
        else if (event.type == teWindowEvent::Type::Mouse1Down)
        {
            inputParams.x = event.x;
            inputParams.y = event.y;
            inputParams.isRightMouseDown = false;
            inputParams.isLeftMouseDown = true;
            inputParams.lastMouseX = inputParams.x;
            inputParams.lastMouseY = inputParams.y;
            inputParams.deltaX = 0;
            inputParams.deltaY = 0;

            io.AddMouseButtonEvent( 0, true );

            if (!io.WantCaptureKeyboard && !io.WantCaptureMouse)
            {
                inputParams.isMovingGizmo = SelectGizmo( event.x, event.y );
            }
        }
        else if (event.type == teWindowEvent::Type::Mouse1Up)
        {
            inputParams.x = event.x;
            inputParams.y = event.y;
            inputParams.isRightMouseDown = false;
            inputParams.deltaX = 0;
            inputParams.deltaY = 0;
            inputParams.lastMouseX = inputParams.x;
            inputParams.lastMouseY = inputParams.y;
            inputParams.isLeftMouseDown = false;

            io.AddMouseButtonEvent( 0, false );

            UnselectGizmo();
            
            if (!io.WantCaptureKeyboard && !io.WantCaptureMouse && !inputParams.isMovingGizmo)
            {
                SelectObject( event.x, event.y );
            }
        }
        else if (event.type == teWindowEvent::Type::Mouse3Down)
        {
            inputParams.x = event.x;
            inputParams.y = event.y;
            inputParams.isMiddleMouseDown = true;
            inputParams.lastMouseX = inputParams.x;
            inputParams.lastMouseY = inputParams.y;
            inputParams.deltaX = 0;
            inputParams.deltaY = 0;
        }
        else if (event.type == teWindowEvent::Type::Mouse3Up)
        {
            inputParams.x = event.x;
            inputParams.y = event.y;
            inputParams.isMiddleMouseDown = false;
            inputParams.lastMouseX = inputParams.x;
            inputParams.lastMouseY = inputParams.y;
            inputParams.deltaX = 0;
            inputParams.deltaY = 0;
            inputParams.moveDir.x = 0;
            inputParams.moveDir.y = 0;
            }
        else if (event.type == teWindowEvent::Type::Mouse2Down)
        {
            inputParams.x = event.x;
            inputParams.y = event.y;
            inputParams.isRightMouseDown = true;
            inputParams.lastMouseX = inputParams.x;
            inputParams.lastMouseY = inputParams.y;
            inputParams.deltaX = 0;
            inputParams.deltaY = 0;
            
            io.AddMouseButtonEvent( 1, true );

            //printf( "mouse 2 down. want capture mouse: %d\n", io.WantCaptureMouse );
        }
        else if (event.type == teWindowEvent::Type::Mouse2Up)
        {
            inputParams.x = event.x;
            inputParams.y = event.y;
            inputParams.isRightMouseDown = false;
            inputParams.deltaX = 0;
            inputParams.deltaY = 0;
            inputParams.lastMouseX = inputParams.x;
            inputParams.lastMouseY = inputParams.y;

            io.AddMouseButtonEvent( 1, false );
        }
        else if (event.type == teWindowEvent::Type::MouseMove)
        {
            inputParams.x = event.x;
            inputParams.y = event.y;
            inputParams.deltaX = float( inputParams.x - inputParams.lastMouseX );
            inputParams.deltaY = float( inputParams.y - inputParams.lastMouseY );
            inputParams.lastMouseX = inputParams.x;
            inputParams.lastMouseY = inputParams.y;

            if (inputParams.isMiddleMouseDown)
            {
                inputParams.moveDir.x = -inputParams.deltaX * 0.01f;
                inputParams.moveDir.y =  inputParams.deltaY * 0.01f;
            }

            SceneMouseMove( (float)inputParams.x, (float)inputParams.y, inputParams.deltaX, inputParams.deltaY, inputParams.isLeftMouseDown);

#if API_METAL
            // TODO: if using mouse on macOS, this should be isRightMouseDown.
            if (inputParams.isLeftMouseDown && !io.WantCaptureMouse)
#else
            if (inputParams.isRightMouseDown && !io.WantCaptureMouse)
#endif
            {
                teTransformOffsetRotate( SceneViewGetCameraIndex(), Vec3( 0, 1, 0 ), -inputParams.deltaX / 100.0f * (float)dt );
                teTransformOffsetRotate( SceneViewGetCameraIndex(), Vec3( 1, 0, 0 ), -inputParams.deltaY / 100.0f * (float)dt );
            }

            io.AddMousePosEvent( (float)inputParams.x, (float)inputParams.y );
        }
        else if (event.type == teWindowEvent::Type::MouseWheel)
        {
            if (io.WantCaptureMouse)
            {
                io.AddMouseWheelEvent( 0, (float)event.wheelDelta ); // on Windows this works right if it's (0, event.wheelDelta)
                continue;
            }

            inputParams.x = event.x;
            inputParams.y = event.y;
            inputParams.lastMouseX = inputParams.x;
            inputParams.lastMouseY = inputParams.y;
            inputParams.wheelMove = event.wheelDelta < 0 ? -1.0f : 1.0f;
        }
    }

    teClearWindowEvents();

    Vec3 moveDir = inputParams.moveDir + inputParams.gamepadMoveDir * 0.005f;
    moveDir.z += inputParams.wheelMove;
    inputParams.gamepadMoveDir = Vec3( 0, 0, 0 );
    inputParams.wheelMove = 0;

    teTransformMoveForward( SceneViewGetCameraIndex(), moveDir.z * (float)dt * 0.5f, false, false, false );
    teTransformMoveRight( SceneViewGetCameraIndex(), moveDir.x * (float)dt * 0.5f );
    teTransformMoveUp( SceneViewGetCameraIndex(), moveDir.y * (float)dt * 0.5f );

    if (inputParams.isMiddleMouseDown)
    {
        inputParams.moveDir = Vec3( 0, 0, 0 );
    }

    return true;
}

int main()
{
    //unsigned width = 2560 / 1;
    //unsigned height = 1440 / 1;
    unsigned width = 750*2, height = 390*2;
    teCreateWindow( width, height, "Theseus Engine Editor" );
    teWindowGetSize( width, height );

    bool flipSprites = false;
#if API_METAL
    flipSprites = true;
#endif

    InitSceneView( width, height, 1, flipSprites );

    double theTime = GetMilliseconds();
    double dt = 0;
    bool isRunning = true;

    while (isRunning)
    {
        double lastTime = theTime;
        theTime = GetMilliseconds();
        dt = theTime - lastTime;

        if (dt < 0)
        {
            dt = 0;
        }

        ImGuiIO& io = ImGui::GetIO();
        io.DeltaTime = dt;

        isRunning = HandleInput( width, height, dt );

        RenderSceneView( inputParams.gridStep );
    }

    return 0;
}
