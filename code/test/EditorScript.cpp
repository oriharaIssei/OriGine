#include "test/EditorScript.h"

/// stl
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>

#ifdef ORIGINE_EDITOR_ENABLED

/// microsoft
#include <Windows.h>
#include <crtdbg.h>

/// externals
#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>
#include <nlohmann/json.hpp>

/// engine
#define RESOURCE_DIRECTORY
#include "component/ComponentRegistry.h"
#include "component/material/light/DirectionalLight.h"
#include "component/material/Material.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/transform/TransformComponents.h"
#include "deltaTime/DeltaTimer.h"
#include "editor/EditorController.h"
#include "editor/profiler/ProfilerWindow.h"
#include "editor/sceneEditor/EntityInspector.h"
#include "editor/sceneEditor/EntityInspectorCommands.h"
#include "editor/sceneEditor/HierarchyArea.h"
#include "editor/sceneEditor/SceneEditor.h"
#include "editor/sceneEditor/SceneViewArea.h"
#include "Engine.h"
#include "EngineInclude.h"
#include "globalVariables/GlobalVariables.h"
#include "imGuiManager/ImGuiManager.h"
#include "input/InputManager.h"
#include "scene/Scene.h"
#include "scene/ArchetypeAsset.h"
#include "scene/SceneSerializer.h"
#include "system/render/TexturedMeshRenderSystem.h"
#include "system/transform/TransformHierarchy.h"
#include "test/ImageCompare.h"
#include "test/UiHooks.h"
#include "winApp/WinApp.h"

#endif // ORIGINE_EDITOR_ENABLED

namespace OriGine::Test {

namespace {

int s_scriptExitCode = 0;

constexpr const char* kScriptFlag = "--editor-script=";

constexpr const char* kHelp = R"(ECS_TestEditor.exe --editor-script=<ファイル>   (test.ps1 -Script <ファイル> でもよい)
1行1命令。# で始まる行はコメント。空白を含む引数は "" で囲む。JSON は行の残り全部。

準備
  new_scene                          新しい空のシーン(描画システム・平行光源・カメラ(0,0,-10))。開始時にも自動で行う
  create <名前>                      Entity を作る
  select <名前>                      インスペクタの編集対象にする
  add <名前> <型>                    コンポーネントを追加する(Scale/Rotate/Translate/Matrix はどれか1つで4つ付く)
  remove <名前> <型>                 コンポーネントを削除する
  set <名前>[/メッシュ番号] <型> <JSON>  値を設定する(書いたキーだけ変わる)。名前/0 はモデルの Material
  load_model <名前> <フォルダ> <ファイル>  engine/resource からの相対。ModelMeshRenderer が無ければ足す
  load_entity <ディレクトリ> <名前>  engine/resource からの .ent を読み込む(+ EntityFromFile と同じコマンド)
  dialog <フォルダ> <ファイル名>     次に開くファイル選択の画面の答え(application/resource からの相対)
  camera <x> <y> <z> [qx qy qz qw]   シーンビューのカメラ
  parent <子> <親|none>              座標の親を付ける(インスペクタの Parent と同じコマンド。見た目の位置は保つ)
  move <名前> <x> <y> <z> <フレーム数>  Translate を少しずつ動かす
  frames <N>                         フレームを進める
  focus on|off                       ウィンドウが前面かどうかを偽る(既定は on)
  undo [N] / redo [N]                EditorController の Undo / Redo

画面操作(<対象> は [ウィンドウ名/]ラベル[[要素番号]]。ラベルは全体・## より前の表示名で探し、無ければ前方一致。ウィンドウ名/#CLOSE は閉じるボタン)
  click <対象>                       クリックする
  open <対象>                        閉じた見出し・ツリーを開く
  input <対象> <文字列>              Ctrl+クリックして入力し Enter(Drag / InputText)
  key <キー>                         ctrl+z, ctrl+shift+z, ctrl+y, ctrl+c, ctrl+v, enter, escape, delete

検証
  expect <名前> <型> <JSON>          書いたキーの値が一致する(数値の許容差 0.0001)
  expect_missing <名前> [型]         Entity(型を書けばそのコンポーネント)が無い
  expect_no_item <対象>              画面に部品が出ていない
  expect_parent <子> <親|none>       座標の親(深さの配列も合っていること)
  expect_checked <対象> yes|no       チェックボックスの状態
  archetype_dir <フォルダ>           ArcheType の場所を EditorTests の下に向ける(既定は出力先の一時フォルダ)
  archetype_file <名前> <中身>       一時フォルダに ArcheType のファイルを書く(壊れた中身も可)
  expect_archetype <名前> <JSON>     保存されたファイルの中身 / expect_no_archetype <名前>
  expect_types <名前> <型名>...      Entity の持つ型がちょうどこの組み合わせ
  remember <名前> / expect_remembered <名前>  Entity の Handle を控える / 同じであること
  expect_name_field <名前>           インスペクタの名前欄に表示されている文字列
  expect_rotation_field <x> <y> <z>  Transform の Rotation の欄に表示している角度(度)
  expect_instanced <名前> yes|no     まとめて描く経路かどうか
  capture <画像名>                   シーンビューの絵を取っておく
  same <画像A> <画像B> [許容差 千分率]  既定は完全一致。千分率は、描かれた画素のうち違ってよい割合
  differ <画像A> <画像B> <画素数>    違う画素が指定数より多い
  drawn <画像> <画素数>              背景でない画素が指定数より多い
  color <画像> red|green|blue <画素数>  その色が強い画素が指定数より多い
  save <画像>                        PNG で保存する(generated/EditorTests/<スクリプト名>/)
)";

#ifdef ORIGINE_EDITOR_ENABLED

//==============================================================================
// ImGui のフックで集める部品
//==============================================================================

struct UiItem {
    ImGuiID id          = 0;
    ImRect rect;
    ImGuiWindow* window = nullptr;
    std::string label;
    ImGuiItemStatusFlags flags = 0;
};

struct VectorWidget {
    std::string label;
    ImGuiWindow* window = nullptr;
    std::vector<ImGuiID> ids;
};

bool s_isRecording = false;
std::optional<std::pair<std::string, std::string>> s_dialogAnswer; // 次のファイル選択の答え
std::vector<UiItem> s_items, s_lastItems; // 作りかけのフレームと、描き終えた直近のフレーム
std::vector<VectorWidget> s_vectors, s_lastVectors;

//==============================================================================
// 差し替える入力
//==============================================================================

struct ScriptInput {
    ImVec2 mousePos = {-100.f, -100.f};
    bool mouseDown  = false;
    std::set<ImGuiKey> keys;
    std::string chars; // 次のフレームに一度だけ入れる
    KeyboardState keyboard{};
    MouseState mouse{};
} s_input;

// 押したままかどうかを毎フレーム入れ直すキー
constexpr ImGuiKey kScriptKeys[] = {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiKey_LeftCtrl, ImGuiKey_LeftShift,
    ImGuiKey_A, ImGuiKey_C, ImGuiKey_V, ImGuiKey_Y, ImGuiKey_Z, ImGuiKey_Enter, ImGuiKey_Escape, ImGuiKey_Delete};

void FeedImGuiInput() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiIO& io     = ImGui::GetIO();
    // Win32 バックエンドが積んだ実際のカーソル・キー・フォーカスの出来事は捨てる
    g.InputEventsQueue.resize(0);
    // 画面の大きさと時間もウィンドウの状態に依存させない
    io.DisplaySize = ImVec2(1280.f, 720.f);
    io.DeltaTime   = 1.f / 60.f;
    io.AddMousePosEvent(s_input.mousePos.x, s_input.mousePos.y);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, s_input.mouseDown);
    for (ImGuiKey key : kScriptKeys) {
        io.AddKeyEvent(key, s_input.keys.contains(key));
    }
    if (!s_input.chars.empty()) {
        io.AddInputCharactersUTF8(s_input.chars.c_str());
        s_input.chars.clear();
    }
    s_items.clear();
    s_vectors.clear();
}

//==============================================================================
// レイアウト。imgui.ini に左右されないよう固定する(どれもドッキングしない)
//==============================================================================

constexpr const char* kLayout = R"([Window][SceneEditorWindow]
Pos=0,0
Size=1280,720
[Window][HierarchyArea]
Pos=0,40
Size=200,400
[Window][SystemInspectorArea]
Pos=0,440
Size=200,280
[Window][SceneViewArea]
Pos=200,40
Size=640,480
[Window][DevelopControlArea]
Pos=200,520
Size=320,200
[Window][DebugCamera]
Pos=520,520
Size=320,200
[Window][EntityInspectorArea]
Pos=840,40
Size=440,680
[Window][SelectAddComponentArea]
Pos=220,100
Size=360,500
[Window][ArchetypeEditorArea]
Pos=420,60
Size=360,620
[Window][ProfilerOverviewArea]
Pos=200,40
Size=300,480
[Window][ProfilerTreeArea]
Pos=520,40
Size=600,480
)";

//==============================================================================
// 実行
//==============================================================================

constexpr int kMaxFramesPerCommand = 2000;
constexpr const char* kSceneName   = "__EditorScript__";

[[noreturn]] void Fail(const std::string& _why) {
    throw std::runtime_error(_why);
}

std::string_view DisplayName(const std::string& _label) {
    return std::string_view(_label).substr(0, _label.find("##"));
}

/// <summary>_expected に書いたキーが _actual と一致するか。数値は許容差付き</summary>
bool Matches(const nlohmann::json& _expected, const nlohmann::json& _actual) {
    if (_expected.is_object()) {
        for (const auto& [key, value] : _expected.items()) {
            if (!_actual.is_object() || !_actual.contains(key) || !Matches(value, _actual.at(key))) {
                return false;
            }
        }
        return true;
    }
    if (_expected.is_array()) {
        if (!_actual.is_array() || _actual.size() != _expected.size()) {
            return false;
        }
        for (size_t i = 0; i < _expected.size(); ++i) {
            if (!Matches(_expected[i], _actual[i])) {
                return false;
            }
        }
        return true;
    }
    if (_expected.is_number() && _actual.is_number()) {
        return std::abs(_expected.get<double>() - _actual.get<double>()) <= 1e-4;
    }
    return _expected == _actual;
}

/// <summary>1行の引数を読み進める</summary>
struct Args {
    std::istringstream stream;

    bool TryNext(std::string& _out) {
        stream >> std::ws;
        if (stream.peek() == '"') {
            stream.get();
            return static_cast<bool>(std::getline(stream, _out, '"'));
        }
        return static_cast<bool>(stream >> _out);
    }
    std::string Next() {
        std::string token;
        if (!TryNext(token)) {
            Fail("引数が足りません");
        }
        return token;
    }
    float Float() { return std::stof(Next()); }
    int Int() { return std::stoi(Next()); }
    nlohmann::json Json() {
        std::string rest;
        std::getline(stream >> std::ws, rest);
        return nlohmann::json::parse(rest);
    }
};

class ScriptRunner {
public:
    explicit ScriptRunner(std::filesystem::path _outputDirectory) : outputDirectory_(std::move(_outputDirectory)) {
        s_dialogAnswer.reset(); // 前のスクリプトが使わなかった答えを持ち越さない
        // ArcheType はユーザーの application/resource ではなく、スクリプトごとの出力先に読み書きする
        std::error_code error;
        std::filesystem::remove_all(outputDirectory_ / "archetypes", error);
        ArchetypeAsset::SetDirectory((outputDirectory_ / "archetypes").string());
    }

    void Setup() {
        // ユーザーの設定・シーンを書き換えない。このプロセスは実行後に終了するので、戻さない
        GlobalVariables::isSaveEnabled = false;
        // assert はダイアログで止めず、標準エラーに出して落とす(無人実行で固まらないように)
        _set_error_mode(_OUT_TO_STDERR);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
        _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);

        ImGuiIO& io    = ImGui::GetIO();
        io.IniFilename = nullptr;
        ImGui::LoadIniSettingsFromMemory(kLayout);

        for (const auto& [name, window] : Editor().GetEditorWindows()) {
            if (window.get() != static_cast<::Editor::Window*>(&SceneWindow())) {
                window->SetOpen(false, true);
            }
        }

        engine_.GetDeltaTimer()->EnableFixedDeltaTime(1.f / 60.f);
        engine_.GetWinApp()->SetActivityOverride(true);
        InputManager::GetInstance()->GetKeyboard()->SetOverride(&s_input.keyboard);
        InputManager::GetInstance()->GetMouse()->SetOverride(&s_input.mouse);
        ImGuiManager::GetInstance()->SetPreNewFrame(&FeedImGuiInput);
        ImGui::GetCurrentContext()->TestEngineHookItems = true;
        s_isRecording                                   = true;

        NewScene();
    }

    void Execute(const std::string& _command, Args& _args) {
        frames_ = 0;
        if (_command == "new_scene") {
            NewScene();
        } else if (_command == "create") {
            auto* area = static_cast<HierarchyArea*>(SceneWindow().GetArea("HierarchyArea").get());
            Push(std::make_unique<EntityHierarchyRegion::CreateEntityCommand>(area, _args.Next()));
        } else if (_command == "select") {
            Select(Find(_args.Next()));
        } else if (_command == "add") {
            const EntityHandle entity = Find(_args.Next());
            const std::string type    = _args.Next();
            Push(std::make_unique<AddComponentCommand>(std::list<EntityHandle>{entity}, type));
            Require(entity, type);
        } else if (_command == "remove") {
            const EntityHandle entity = Find(_args.Next());
            const std::string type    = _args.Next();
            Require(entity, type);
            Select(entity);
            Push(std::make_unique<RemoveComponentFromEditListCommand>(Inspector(), std::vector<std::string>{type}));
        } else if (_command == "set") {
            const EntityHandle entity = Find(_args.Next());
            const std::string type    = _args.Next();
            Set(entity, type, _args.Json());
        } else if (_command == "load_model") {
            const std::string name      = _args.Next();
            const std::string directory = _args.Next();
            LoadModel(Find(name), kEngineResourceDirectory + "/" + directory, _args.Next());
        } else if (_command == "load_entity") {
            // 画面のボタンは OS のファイル選択を開くので、同じコマンドを直接積む。読めない場合を試すのでここでは失敗にしない
            auto* area                  = static_cast<HierarchyArea*>(SceneWindow().GetArea("HierarchyArea").get());
            const std::string directory = _args.Next();
            Push(std::make_unique<EntityHierarchyRegion::LoadEntityCommand>(area, kEngineResourceDirectory + "/" + directory, _args.Next()));
        } else if (_command == "expect_name_field") {
            // 入力欄の中身は部品のフックから取れないので、欄が表示している文字列を直接見る
            const std::string expected = _args.Next();
            Step(3);
            if (const std::string actual = Inspector()->GetEditEntityName(); actual != expected) {
                Fail(std::format("名前欄が違います。期待 {} / 実際 {}", expected, actual));
            }
        } else if (_command == "expect_rotation_field") {
            const Vec3f expected = {_args.Float(), _args.Float(), _args.Float()};
            Step(3);
            for (const auto& [regionName, region] : Inspector()->GetRegions()) {
                if (const auto* components = dynamic_cast<const EntityComponentRegion*>(region.get())) {
                    const Vec3f actual = components->GetEulerDegrees();
                    if ((actual - expected).length() > 0.01f) {
                        Fail(std::format("Rotation の欄が違います。実際 {} {} {}", actual[X], actual[Y], actual[Z]));
                    }
                }
            }
        } else if (_command == "archetype_dir") {
            // 保存済みのファイルを読むだけの時に、EditorTests の下の固定のフォルダを指す
            ArchetypeAsset::SetDirectory(kEngineResourceDirectory + "/EditorTests/" + _args.Next());
        } else if (_command == "archetype_file") {
            const std::string name = _args.Next();
            std::string content;
            std::getline(_args.stream >> std::ws, content);
            std::filesystem::create_directories(outputDirectory_ / "archetypes");
            std::ofstream(outputDirectory_ / "archetypes" / (name + ".archetype")) << content;
        } else if (_command == "expect_archetype") {
            const std::string name        = _args.Next();
            const nlohmann::json expected = _args.Json();
            std::ifstream file(outputDirectory_ / "archetypes" / (name + ".archetype"));
            if (!file) {
                Fail("ArcheType のファイルがありません");
            }
            if (const nlohmann::json actual = nlohmann::json::parse(file); !Matches(expected, actual)) {
                Fail(std::format("ArcheType が違います。実際 {}", actual.dump()));
            }
        } else if (_command == "expect_no_archetype") {
            if (std::filesystem::exists(outputDirectory_ / "archetypes" / (_args.Next() + ".archetype"))) {
                Fail("ArcheType のファイルがあります");
            }
        } else if (_command == "expect_types") {
            const EntityHandle entity = Find(_args.Next());
            ComponentMask expected;
            for (std::string type; _args.TryNext(type);) {
                expected.set(TypeId(type));
            }
            if (const ComponentMask actual = Current().GetComponentMask(entity); actual != expected) {
                std::string names;
                for (ComponentTypeId typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
                    if (actual.test(typeId)) {
                        names += ComponentRegistry::GetInstance()->GetTypeName(typeId) + " ";
                    }
                }
                Fail("型の構成が違います。実際 " + names);
            }
        } else if (_command == "remember") {
            const std::string name = _args.Next();
            remembered_[name]      = Find(name);
        } else if (_command == "expect_remembered") {
            const std::string name = _args.Next();
            if (Find(name) != remembered_.at(name)) {
                Fail("Handle が変わっています");
            }
        } else if (_command == "dialog") {
            const std::string directory = _args.Next();
            AnswerNextFileDialog(directory, _args.Next());
        } else if (_command == "camera") {
            CameraTransform& camera = Camera();
            camera.translate        = {_args.Float(), _args.Float(), _args.Float()};
            camera.rotate           = {0.f, 0.f, 0.f, 1.f};
            if (std::string x; _args.TryNext(x)) {
                camera.rotate = {std::stof(x), _args.Float(), _args.Float(), _args.Float()};
            }
            camera.UpdateMatrix();
            Step();
        } else if (_command == "parent") {
            // コンボはテスト用のフックにラベルが出ないので、画面からは選べない
            const EntityHandle child = Find(_args.Next());
            const std::string parent = _args.Next();
            Push(std::make_unique<ChangeParentCommand>(Inspector(), child, parent == "none" ? EntityHandle() : Find(parent)));
        } else if (_command == "expect_parent") {
            const EntityHandle child = Find(_args.Next());
            const std::string parent = _args.Next();
            ExpectParent(child, parent == "none" ? EntityHandle() : Find(parent));
        } else if (_command == "move") {
            const std::string name = _args.Next();
            const Vec3f to         = {_args.Float(), _args.Float(), _args.Float()};
            const int count        = _args.Int();
            const Vec3f from       = Translation(Find(name)).value;
            for (int i = 1; i <= count; ++i) {
                Translation(Find(name)).value = Vec3f(from + (to - from) * (static_cast<float>(i) / static_cast<float>(count)));
                Step();
            }
        } else if (_command == "frames") {
            Step(_args.Int());
        } else if (_command == "focus") {
            engine_.GetWinApp()->SetActivityOverride(_args.Next() == "on");
            Step();
        } else if (_command == "undo" || _command == "redo") {
            std::string count = "1";
            _args.TryNext(count);
            for (int i = 0; i < std::stoi(count); ++i) {
                _command == "undo" ? Editor().Undo() : Editor().Redo();
                Step(); // Entity の削除は次のフレームで行われる
            }
        } else if (_command == "click") {
            Click(Locate(_args.Next()));
        } else if (_command == "open") {
            const UiItem item = Locate(_args.Next());
            if (!(item.flags & ImGuiItemStatusFlags_Openable)) {
                Fail("開ける部品ではありません");
            }
            if (!(item.flags & ImGuiItemStatusFlags_Opened)) {
                Click(item);
            }
        } else if (_command == "input") {
            const UiItem item      = Locate(_args.Next());
            const std::string text = _args.Next();
            Input(item, text);
        } else if (_command == "key") {
            Key(_args.Next());
        } else if (_command == "expect") {
            const EntityHandle entity     = Find(_args.Next());
            const std::string type        = _args.Next();
            const nlohmann::json expected = _args.Json();
            const nlohmann::json actual   = Get(entity, type);
            if (!Matches(expected, actual)) {
                Fail(std::format("値が違います。期待 {} / 実際 {}", expected.dump(), actual.dump()));
            }
        } else if (_command == "expect_missing") {
            const std::string name = _args.Next();
            const auto found       = FindAll(name);
            std::string type;
            if (!_args.TryNext(type)) {
                if (!found.empty()) {
                    Fail("Entity があります");
                }
            } else if (Current().GetComponentRaw(Find(name), TypeId(type))) {
                Fail("コンポーネントがあります");
            }
        } else if (_command == "expect_no_item") {
            const std::string target = _args.Next();
            Step(3);
            if (!Matching(Parse(target)).empty()) {
                Fail("部品が見えています");
            }
        } else if (_command == "expect_checked") {
            const UiItem item = Locate(_args.Next());
            if (!(item.flags & ImGuiItemStatusFlags_Checkable)) {
                Fail("チェックボックスではありません");
            }
            if (((item.flags & ImGuiItemStatusFlags_Checked) != 0) != (_args.Next() == "yes")) {
                Fail("チェックの状態が違います");
            }
        } else if (_command == "expect_instanced") {
            const EntityHandle entity = Find(_args.Next());
            const bool expected       = _args.Next() == "yes";
            if (IsInstanced(entity) != expected) {
                Fail(expected ? "まとめて描かれていません" : "まとめて描かれています");
            }
        } else if (_command == "capture") {
            const std::string name = _args.Next();
            CapturedImage image    = CaptureRenderTexture(*Current().GetSceneView());
            if (image.pixels.empty()) {
                Fail("画像を読み戻せません");
            }
            images_[name] = std::move(image);
        } else if (_command == "same") {
            const std::string a = _args.Next(), b = _args.Next();
            std::string tolerance = "0", permille = "0";
            if (_args.TryNext(tolerance)) {
                permille = _args.Next();
            }
            const size_t differ = CountDifferentPixels(Picture(a).pixels, Picture(b).pixels, std::stoi(tolerance));
            const size_t drawn  = CountDrawnPixels(Picture(a).pixels);
            if (differ * 1000 > drawn * static_cast<size_t>(std::stoi(permille))) {
                Save(a);
                Save(b);
                Fail(std::format("{} と {} が {} 画素違います(描かれた画素 {})。PNG: {}", a, b, differ, drawn, outputDirectory_.string()));
            }
        } else if (_command == "differ") {
            const std::string a = _args.Next(), b = _args.Next();
            const size_t differ = CountDifferentPixels(Picture(a).pixels, Picture(b).pixels);
            if (const int minimum = _args.Int(); differ <= static_cast<size_t>(minimum)) {
                Save(a);
                Save(b);
                Fail(std::format("{} と {} の違いが {} 画素しかありません。PNG: {}", a, b, differ, outputDirectory_.string()));
            }
        } else if (_command == "drawn") {
            const std::string name = _args.Next();
            const size_t drawn     = CountDrawnPixels(Picture(name).pixels);
            if (drawn <= static_cast<size_t>(_args.Int())) {
                Save(name);
                Fail(std::format("描かれた画素が {} しかありません", drawn));
            }
        } else if (_command == "color") {
            const std::string name = _args.Next(), color = _args.Next();
            const int channel = color == "red" ? 0 : color == "green" ? 1 : color == "blue" ? 2 : -1;
            if (channel < 0) {
                Fail("色は red / green / blue です");
            }
            const auto& pixels = Picture(name).pixels; // シーンビューは RGBA
            size_t count       = 0;
            for (size_t i = 0; i + 3 < pixels.size(); i += 4) {
                const int other = (std::max)(pixels[i + (channel + 1) % 3], pixels[i + (channel + 2) % 3]);
                count += pixels[i + channel] > other + 40 ? 1 : 0;
            }
            if (count <= static_cast<size_t>(_args.Int())) {
                Save(name);
                Fail(std::format("{} の画素が {} しかありません", color, count));
            }
        } else if (_command == "save") {
            Save(_args.Next());
        } else {
            Fail("知らない命令です(--editor-script=help)");
        }
    }

private:
    //------------------------------------------------------------------ フレーム

    /// <summary>ECS_TestEditor::Run と同じ順で1フレーム回す</summary>
    void Step(int _count = 1) {
        for (int i = 0; i < _count; ++i) {
            if (++frames_ > kMaxFramesPerCommand) {
                Fail("1命令のフレーム数の上限を超えました");
            }
            if (engine_.ProcessMessage()) {
                Fail("ウィンドウが閉じられました");
            }
            engine_.BeginFrame();
            Editor().Update();
            engine_.EndFrame();
            engine_.ScreenPreDraw();
            engine_.ScreenPostDraw();
            s_lastItems.swap(s_items);
            s_lastVectors.swap(s_vectors);
        }
    }

    //------------------------------------------------------------------ シーン

    static EditorController& Editor() { return *EditorController::GetInstance(); }
    static SceneEditorWindow& SceneWindow() { return *Editor().GetWindow<SceneEditorWindow>(); }
    static Scene& Current() { return *SceneWindow().GetCurrentScene(); }
    static EntityInspectorArea* Inspector() { return static_cast<EntityInspectorArea*>(SceneWindow().GetArea("EntityInspectorArea").get()); }
    static CameraTransform& Camera() { return static_cast<SceneViewArea*>(SceneWindow().GetArea("SceneViewArea").get())->GetDebugCamera()->GetCameraTransformRef(); }

    void Push(std::unique_ptr<IEditCommand> _command) {
        Editor().PushCommand(std::move(_command));
        Step();
    }

    void NewScene() {
        SceneWindow().ChangeScene(kSceneName);
        Step(2);
        Scene& scene = Current();
        scene.RegisterSystem("TexturedMeshRenderSystem", 0, true);
        const EntityHandle light = scene.CreateEntity("Light");
        scene.AddComponent<DirectionalLight>(light);
        DirectionalLight* component = scene.GetComponent<DirectionalLight>(light);
        component->intensity        = 1.f;
        component->direction        = Vec3f(Vec3f(0.4f, -0.8f, 0.45f).normalize());
        Camera().translate          = {0.f, 0.f, -10.f};
        Step(3);
        // ウィンドウのフォーカスなど、準備で積まれた履歴は undo の対象にしない
        Editor().ClearCommandHistory();
    }

    //------------------------------------------------------------------ Entity と値

    std::vector<EntityHandle> FindAll(const std::string& _name) {
        std::vector<EntityHandle> found;
        for (const Entity& entity : Current().GetEntityRepositoryRef()->GetEntities()) {
            if (entity.IsAlive() && (entity.GetDataType() == _name || entity.GetUniqueID() == _name)) {
                found.push_back(entity.GetHandle());
            }
        }
        return found;
    }

    /// <summary>名前から引く。"名前/N" はメッシュ N の Material を持つ子 Entity</summary>
    EntityHandle Find(const std::string& _name) {
        const size_t slash     = _name.find('/');
        const std::string name = _name.substr(0, slash);
        const auto found       = FindAll(name);
        if (found.size() != 1) {
            Fail(std::format("Entity '{}' が {} 個あります", name, found.size()));
        }
        if (slash == std::string::npos) {
            return found[0];
        }
        const ModelMeshRenderer* renderer = Current().GetComponent<ModelMeshRenderer>(found[0]);
        const int mesh                    = std::stoi(_name.substr(slash + 1));
        if (!renderer || mesh < 0 || mesh >= renderer->GetMaterialHandleCount()) {
            Fail("そのメッシュの Material はありません");
        }
        return renderer->GetMaterialHandle(mesh);
    }

    static ComponentTypeId TypeId(const std::string& _type) {
        const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(_type);
        if (typeId == kInvalidComponentTypeId) {
            Fail("登録されていない型です: " + _type);
        }
        return typeId;
    }

    void Require(const EntityHandle& _entity, const std::string& _type) {
        if (!Current().GetComponentRaw(_entity, TypeId(_type))) {
            Fail(_type + " がありません");
        }
    }

    nlohmann::json Get(const EntityHandle& _entity, const std::string& _type) {
        Require(_entity, _type);
        nlohmann::json value;
        if (!SceneSerializer::SaveComponentToJson(&Current(), _entity, TypeId(_type), value)) {
            Fail(_type + " は JSON にできません");
        }
        return value;
    }

    void Set(const EntityHandle& _entity, const std::string& _type, const nlohmann::json& _patch) {
        nlohmann::json value = Get(_entity, _type);
        // from_json は知らないキーを黙って読み飛ばすので、書き間違いはここで止める
        for (const auto& [key, unused] : _patch.items()) {
            if (!value.contains(key)) {
                Fail(std::format("{} にキー '{}' はありません。今の値: {}", _type, key, value.dump()));
            }
        }
        value.merge_patch(_patch);
        const ComponentTypeId typeId = TypeId(_type);
        const ComponentInfo& info    = ComponentInfoRegistry::GetComponentInfo(typeId);
        // Initialize を持つ型は、描画の番号などの実行時の状態を残さないように作り直してから、シーンの読み込みと同じ順で入れる
        if (info.initialize_) {
            Current().RemoveComponentById(typeId, _entity);
            Current().AddComponentById(typeId, _entity);
        }
        SceneSerializer::LoadComponentFromJson(&Current(), _entity, typeId, value);
        if (info.initialize_) {
            info.initialize_(Current().GetComponentRaw(_entity, typeId), &Current(), _entity);
        }
        Step();
    }

    void ExpectParent(const EntityHandle& _child, const EntityHandle& _parent) {
        const TransformHierarchy& hierarchy = *Current().GetTransformHierarchy();
        const EntityRepository& entities    = *Current().GetEntityRepository();
        const EntityRef child               = entities.GetRef(_child);
        const EntityRef actual              = hierarchy.GetParent(child);
        if (!_parent.IsValid()) {
            if (actual.IsValid() || hierarchy.GetDepth(child) != 0) {
                Fail("親があります");
            }
            return;
        }
        const EntityRef parent = entities.GetRef(_parent);
        if (actual != parent) {
            Fail("親が違います");
        }
        const uint32_t depth   = hierarchy.GetDepth(child);
        const auto& children   = hierarchy.GetChildren(parent);
        if (depth != hierarchy.GetDepth(parent) + 1 || std::ranges::count(children, child) != 1
            || std::ranges::count(hierarchy.GetLevels()[depth - 1], child) != 1) {
            Fail("親は合っていますが、深さの配列か子の一覧が食い違っています");
        }
    }

    void Select(const EntityHandle& _entity) {
        Push(std::make_unique<ChangeEditEntityCommand>(Inspector(), _entity, Inspector()->GetEditEntityHandle()));
    }

    void LoadModel(const EntityHandle& _entity, const std::string& _directory, const std::string& _file) {
        if (!std::filesystem::exists(_directory + "/" + _file)) {
            Fail("モデルがありません: " + _directory + "/" + _file);
        }
        if (!Current().GetComponent<ModelMeshRenderer>(_entity)) {
            Push(std::make_unique<AddComponentCommand>(std::list<EntityHandle>{_entity}, "ModelMeshRenderer"));
        }
        ModelMeshRenderer* renderer = Current().GetComponent<ModelMeshRenderer>(_entity);
        renderer->SetSingleModel(_directory, _file);
        renderer->Initialize(&Current(), _entity);
        InitializeMaterialFromModelFile(renderer, &Current(), _entity);
        Step();
    }

    Translate& Translation(const EntityHandle& _entity) {
        Require(_entity, "Translate");
        return *Current().GetComponent<Translate>(_entity);
    }

    bool IsInstanced(const EntityHandle& _entity) {
        auto& instancing = static_cast<TexturedMeshRenderSystem*>(Current().GetSystem("TexturedMeshRenderSystem").get())->GetInstancedMeshManager();
        if (const ModelMeshRenderer* model = Current().GetComponent<ModelMeshRenderer>(_entity)) {
            return instancing.IsUsed(model->GetInstanceHandle());
        }
        if (const BoxRenderer* box = Current().GetComponent<BoxRenderer>(_entity)) {
            return instancing.IsUsed(box->GetInstanceHandle());
        }
        Fail("ModelMeshRenderer も BoxRenderer もありません");
    }

    const CapturedImage& Picture(const std::string& _name) {
        const auto itr = images_.find(_name);
        if (itr == images_.end()) {
            Fail("capture していない画像です: " + _name);
        }
        return itr->second;
    }

    void Save(const std::string& _name) {
        std::filesystem::create_directories(outputDirectory_);
        if (!SavePng(Picture(_name), outputDirectory_ / (_name + ".png"))) {
            Fail("PNG を保存できません");
        }
    }

    //------------------------------------------------------------------ 画面操作

    struct Target {
        std::string window; // 空ならどこでも
        std::string label;
        int element = -1;
    };

    static Target Parse(std::string _text) {
        Target target;
        if (const size_t slash = _text.find('/'); slash != std::string::npos) {
            target.window = _text.substr(0, slash);
            _text         = _text.substr(slash + 1);
        }
        if (const size_t open = _text.rfind('['); open != std::string::npos && _text.back() == ']') {
            target.element = std::stoi(_text.substr(open + 1));
            _text          = _text.substr(0, open);
        }
        target.label = _text;
        return target;
    }

    /// <summary>直近のフレームから探す。ラベル全体・表示名の一致が無ければ、前方一致</summary>
    static std::vector<UiItem> Matching(const Target& _target) {
        // タイトルバーの閉じるボタンはラベルを持たないので、ID で引く
        if (_target.label == "#CLOSE") {
            for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows) {
                if (window->WasActive && _target.window == window->Name) {
                    for (UiItem item : s_lastItems) {
                        if (item.id == window->GetID("#CLOSE")) {
                            item.label = _target.label;
                            return {item};
                        }
                    }
                }
            }
            return {};
        }
        auto inWindow = [&](const ImGuiWindow* _window) {
            return _target.window.empty() || std::string_view(_window->Name).starts_with(_target.window);
        };
        for (const bool isPrefix : {false, true}) {
            auto matches = [&](const std::string& _label) {
                return isPrefix ? _label.starts_with(_target.label) : _label == _target.label || DisplayName(_label) == _target.label;
            };
            std::vector<UiItem> found;
            std::set<ImGuiID> ids;
            if (_target.element < 0) {
                for (const UiItem& item : s_lastItems) {
                    if (!item.label.empty() && inWindow(item.window) && matches(item.label) && ids.insert(item.id).second) {
                        found.push_back(item);
                    }
                }
            } else {
                for (const VectorWidget& widget : s_lastVectors) {
                    if (!inWindow(widget.window) || !matches(widget.label) || _target.element >= static_cast<int>(widget.ids.size())) {
                        continue;
                    }
                    const ImGuiID id = widget.ids[_target.element];
                    for (const UiItem& item : s_lastItems) {
                        if (item.id == id && ids.insert(id).second) {
                            found.push_back(item);
                            found.back().label = std::format("{}[{}]", widget.label, _target.element);
                        }
                    }
                }
            }
            if (!found.empty()) {
                return found;
            }
        }
        return {};
    }

    /// <summary>部品を1つに決める。見つからなければ、スクロールできるウィンドウを順に送って探す</summary>
    UiItem Locate(const std::string& _text) {
        const Target target = Parse(_text);
        Step(); // 直前の命令の結果が画面に出てから探す
        std::vector<UiItem> found = Matching(target);
        if (found.empty()) {
            ImGuiContext& g = *ImGui::GetCurrentContext();
            for (int w = 0; w < g.Windows.Size && found.empty(); ++w) {
                ImGuiWindow* window = g.Windows[w];
                if (!window->WasActive || window->ScrollMax.y <= 0.f) {
                    continue;
                }
                for (float y = 0.f; found.empty(); y += (std::max)(window->InnerClipRect.GetHeight() * 0.5f, 20.f)) {
                    ImGui::SetScrollY(window, (std::min)(y, window->ScrollMax.y));
                    Step(2);
                    found = Matching(target);
                    if (y >= window->ScrollMax.y) {
                        break;
                    }
                }
            }
        }
        if (found.empty()) {
            std::string visible;
            for (const UiItem& item : s_lastItems) {
                if (!item.label.empty() && (target.window.empty() || std::string_view(item.window->Name).starts_with(target.window))) {
                    visible += std::format("\n  {}/{}", item.window->Name, item.label);
                }
            }
            Fail("部品が見つかりません: " + _text + "。今見えている部品:" + visible);
        }
        if (found.size() > 1) {
            std::string candidates;
            for (const UiItem& item : found) {
                candidates += std::format("\n  {}/{}", item.window->Name, item.label);
            }
            Fail("部品が複数あります: " + _text + candidates);
        }
        return found[0];
    }

    /// <summary>画面外ならスクロールして、部品の上にマウスを置く</summary>
    void Hover(const UiItem& _item) {
        ImRect rect         = _item.rect;
        ImGuiWindow* window = _item.window;
        const float offset  = rect.GetCenter().y - window->InnerClipRect.GetCenter().y;
        if (window->ScrollMax.y > 0.f && (rect.GetCenter().y < window->InnerClipRect.Min.y || rect.GetCenter().y > window->InnerClipRect.Max.y)) {
            const float scroll = std::clamp(window->Scroll.y + offset, 0.f, window->ScrollMax.y);
            rect.TranslateY(window->Scroll.y - scroll);
            ImGui::SetScrollY(window, scroll);
            Step(2);
        }
        s_input.mousePos = rect.GetCenter();
        MoveMouse();
        Step(2);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        if (g.HoveredId != _item.id) {
            Fail(std::format("部品 '{}' にマウスが乗りません(手前のウィンドウ: {})", _item.label, g.HoveredWindow ? g.HoveredWindow->Name : "なし"));
        }
    }

    /// <summary>InputManager を読む側(シーンビューの操作など)にも同じマウスを見せる</summary>
    static void MoveMouse() {
        s_input.mouse.mousePos   = {s_input.mousePos.x, s_input.mousePos.y};
        s_input.mouse.buttonData = s_input.mouseDown ? static_cast<uint32_t>(MouseButton::LEFT) : 0;
    }

    void Press(bool _isDown) {
        s_input.mouseDown = _isDown;
        MoveMouse();
        Step();
    }

    void Click(const UiItem& _item) {
        Hover(_item);
        Press(true);
        Press(false);
        Step(2);
    }

    void Chord(const std::vector<std::pair<ImGuiKey, int>>& _keys) {
        for (const auto& [key, dik] : _keys) {
            s_input.keys.insert(key);
            if (dik) {
                s_input.keyboard.keys[dik] = 0x80;
            }
        }
        Step();
        s_input.keys.clear();
        s_input.keyboard = {};
        Step(2);
    }

    void Input(const UiItem& _item, const std::string& _text) {
        Hover(_item);
        s_input.keys = {ImGuiMod_Ctrl, ImGuiKey_LeftCtrl};
        Step();
        Press(true);
        Press(false);
        s_input.keys.clear();
        Step(2);
        if (!ImGui::GetIO().WantTextInput) {
            Fail("テキスト入力になりません");
        }
        Chord({{ImGuiMod_Ctrl, 0}, {ImGuiKey_A, 0}});
        // 空文字は打っても全選択が置き換わらないので、消すキーを押す
        if (_text.empty()) {
            Chord({{ImGuiKey_Delete, 0}});
        }
        s_input.chars = _text;
        Step(2);
        Chord({{ImGuiKey_Enter, 0}});
    }

    void Key(const std::string& _chord) {
        static const std::map<std::string, std::vector<std::pair<ImGuiKey, int>>> kKeys = {
            {"ctrl", {{ImGuiMod_Ctrl, 0}, {ImGuiKey_LeftCtrl, DIK_LCONTROL}}},
            {"shift", {{ImGuiMod_Shift, 0}, {ImGuiKey_LeftShift, DIK_LSHIFT}}},
            {"c", {{ImGuiKey_C, DIK_C}}},
            {"v", {{ImGuiKey_V, DIK_V}}},
            {"y", {{ImGuiKey_Y, DIK_Y}}},
            {"z", {{ImGuiKey_Z, DIK_Z}}},
            {"enter", {{ImGuiKey_Enter, DIK_RETURN}}},
            {"escape", {{ImGuiKey_Escape, DIK_ESCAPE}}},
            {"delete", {{ImGuiKey_Delete, DIK_DELETE}}},
        };
        std::vector<std::pair<ImGuiKey, int>> keys;
        std::istringstream parts(_chord);
        for (std::string part; std::getline(parts, part, '+');) {
            const auto itr = kKeys.find(part);
            if (itr == kKeys.end()) {
                Fail("知らないキーです: " + part);
            }
            keys.insert(keys.end(), itr->second.begin(), itr->second.end());
        }
        Chord(keys);
    }

    Engine& engine_ = *Engine::GetInstance();
    std::filesystem::path outputDirectory_;
    std::map<std::string, EntityHandle> remembered_; // remember で控えた Handle
    std::map<std::string, CapturedImage> images_;
    int frames_ = 0;
};

int RunScript(const std::filesystem::path& _path) {
    if (!EditorController::GetInstance()->GetWindow<SceneEditorWindow>()) {
        std::cout << "[script] エディタでだけ実行できます(ECS_TestEditor.exe)" << std::endl;
        return 1;
    }
    std::ifstream file(_path);
    if (!file) {
        std::cout << "[script] 開けません: " << _path.string() << std::endl;
        return 1;
    }

    ScriptRunner runner(std::filesystem::path("../generated/EditorTests") / _path.stem());
    std::string line = "(開始の準備)";
    int number       = 0;
    try {
        runner.Setup();
        while (std::getline(file, line)) {
            ++number;
            if (number == 1 && line.starts_with("\xEF\xBB\xBF")) {
                line.erase(0, 3);
            }
            Args args{std::istringstream(line)};
            std::string command;
            if (!args.TryNext(command) || command.starts_with("#")) {
                continue;
            }
            // 落ちたときにどの行かが分かるように、実行の前に出す
            std::cout << "[script] " << number << ": " << line << std::endl;
            runner.Execute(command, args);
        }
    } catch (const std::exception& e) {
        std::cout << "[script] FAIL " << _path.filename().string() << ":" << number << ": " << line << "\n[script]   " << e.what() << std::endl;
        LOG_ERROR("EditorScript: {}:{}: {} : {}", _path.string(), number, line, e.what());
        return 1;
    }
    std::cout << "[script] OK " << _path.filename().string() << std::endl;
    return 0;
}

/// <summary>自分の exe をもう1つ起動してスクリプトを実行する。前の実行の状態を持ち越さず、落ちても他のテストが続く</summary>
TestCaseResult RunScriptInChildProcess(const std::filesystem::path& _script) {
    constexpr DWORD kTimeoutMs = 120'000;

    TestCaseResult result;
    const std::filesystem::path directory = std::filesystem::path("../generated/EditorTests") / _script.stem();
    std::filesystem::create_directories(directory);
    const std::filesystem::path logPath = directory / "log.txt";

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    const HANDLE log = CreateFileW(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring commandLine = std::wstring(L"\"") + exe + L"\" \"--editor-script=" + _script.wstring() + L"\"";

    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags    = STARTF_USESTDHANDLES;
    startup.hStdOutput = log;
    startup.hStdError  = log;
    PROCESS_INFORMATION process{};
    DWORD exitCode = 1;
    if (!CreateProcessW(exe, commandLine.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process)) {
        result.diagnosticLines.push_back(std::format("起動できません(error {})", GetLastError()));
    } else {
        if (WaitForSingleObject(process.hProcess, kTimeoutMs) == WAIT_TIMEOUT) {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, INFINITE);
            result.diagnosticLines.push_back("時間切れで止めました");
        }
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    CloseHandle(log);

    result.passed = exitCode == 0;
    std::ifstream file(logPath);
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) {
        // 成功時は結果の1行だけ。失敗時は、実行した行・理由・assert の出力を残す
        if (line.starts_with("[script] OK") || (!result.passed && (line.starts_with("[script]") || line.starts_with("Assertion") || line.starts_with("  ")))) {
            lines.push_back(std::move(line));
        }
    }
    constexpr size_t kTail = 12;
    result.diagnosticLines.insert(result.diagnosticLines.end(), lines.end() - (std::min)(lines.size(), kTail), lines.end());
    if (!result.passed) {
        result.diagnosticLines.push_back(std::format("終了コード {:#x}。ログ: {}", exitCode, logPath.string()));
    }
    return result;
}

#endif // ORIGINE_EDITOR_ENABLED

} // namespace

bool RunCliEditorScriptIfRequested(const std::vector<std::string>& _commandLines) {
    for (const std::string& argument : _commandLines) {
        if (!argument.starts_with(kScriptFlag)) {
            continue;
        }
#ifdef ORIGINE_EDITOR_ENABLED
        // GUI アプリなので、リダイレクトされていなければ呼び出し元のコンソールへ出す
        if (!GetStdHandle(STD_OUTPUT_HANDLE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE* stream = nullptr;
            freopen_s(&stream, "CONOUT$", "w", stdout);
            freopen_s(&stream, "CONOUT$", "w", stderr);
        }
        SetConsoleOutputCP(CP_UTF8);
#endif
        const std::string value = argument.substr(std::string_view(kScriptFlag).size());
        if (value == "help") {
            std::cout << kHelp << std::endl;
            s_scriptExitCode = 0;
        } else {
#ifdef ORIGINE_EDITOR_ENABLED
            s_scriptExitCode = RunScript(std::filesystem::path(std::u8string(value.begin(), value.end())));
#else
            std::cout << "[script] この構成(Release)にはエディタがありません" << std::endl;
            s_scriptExitCode = 1;
#endif
        }
        return true;
    }
    return false;
}

int GetEditorScriptExitCode() {
    return s_scriptExitCode;
}

std::vector<TestCaseEntry> MakeEditorTestCases() {
    std::vector<TestCaseEntry> cases;
#ifdef ORIGINE_EDITOR_ENABLED
    if (!EditorController::GetInstance()->GetWindow<SceneEditorWindow>()) {
        return cases;
    }
    // 値の等しい行で「どちらも先」を返すと std::sort の決まりに反し、Debug は assert で止まる。
    // 表の描画は Develop では落ちないことがあるので、比較そのものを調べる
    cases.push_back({"profiler_sort_order", [] {
        TestCaseResult result;
        const Profiling::ProfileTreeNode node{"Same", 1, 1.0, 1.0, {}};
        for (int32_t mode = 0; mode < 4; ++mode) {
            for (const bool descending : {false, true}) {
                if (IsProfileNodeBefore(node, node, mode, descending)) {
                    result.passed = false;
                    result.diagnosticLines.push_back(std::format("等しい行が自分より先になる sortMode={} descending={}", mode, descending));
                }
            }
        }
        return result;
    }});

    std::vector<std::filesystem::path> scripts;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(kEngineResourceDirectory + "/EditorTests", error)) {
        if (entry.is_regular_file() && entry.path().extension() == ".txt") {
            scripts.push_back(entry.path());
        }
    }
    std::sort(scripts.begin(), scripts.end());
    for (const auto& script : scripts) {
        cases.push_back({script.stem().string(), [script] { return RunScriptInChildProcess(script); }});
    }
#endif
    return cases;
}

#ifdef ORIGINE_EDITOR_ENABLED

VectorWidgetRecorder::VectorWidgetRecorder(const std::string& _label, int _size, bool _isColor) {
    if (!s_isRecording) {
        return;
    }
    // DragScalarN などと同じ組み立て: PushID(label) → PushID(i) → ""。ColorEdit は PushID(label) → "##X" など
    constexpr const char* kColorIds[] = {"##X", "##Y", "##Z", "##W"};
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    VectorWidget widget{_label, window, {}};
    const ImGuiID base = window->GetID(_label.c_str());
    for (int i = 0; i < _size; ++i) {
        widget.ids.push_back(_isColor ? ImHashStr(kColorIds[i], 0, base) : ImHashStr("", 0, ImHashData(&i, sizeof(i), base)));
    }
    s_vectors.push_back(std::move(widget));
}

void AnswerNextFileDialog(const std::string& _directory, const std::string& _filename) {
    s_dialogAnswer = {_directory, _filename};
}

bool TakeFileDialogAnswer(std::string& _directory, std::string& _filename) {
    if (!s_dialogAnswer) {
        return false;
    }
    std::tie(_directory, _filename) = *s_dialogAnswer;
    s_dialogAnswer.reset();
    return true;
}

#endif // ORIGINE_EDITOR_ENABLED

} // namespace OriGine::Test

#if defined(ORIGINE_EDITOR_ENABLED) && defined(IMGUI_ENABLE_TEST_ENGINE)

//==============================================================================
// imgui が呼ぶフック(g.TestEngineHookItems が立っている間だけ呼ばれる)
//==============================================================================

void ImGuiTestEngineHook_ItemAdd(ImGuiContext* _context, ImGuiID _id, const ImRect& _rect, const ImGuiLastItemData*) {
    // ラベルは ItemInfo で後から付く。画面外で切り捨てられる部品は ItemInfo が来ないので、位置だけ残る
    OriGine::Test::s_items.push_back({_id, _rect, _context->CurrentWindow, {}, 0});
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID _id, const char* _label, ImGuiItemStatusFlags _flags) {
    auto& items = OriGine::Test::s_items;
    for (auto itr = items.rbegin(); itr != items.rend(); ++itr) {
        if (itr->id == _id) {
            itr->label = _label ? _label : "";
            itr->flags = _flags;
            return;
        }
    }
}

void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}

const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) {
    return nullptr;
}

#endif
