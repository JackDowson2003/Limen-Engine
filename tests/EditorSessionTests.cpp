#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "Project/EditorSession.h"
#include "UI/Panels/DetailsTransformInput.h"

namespace
{
    namespace fs = std::filesystem;

    static_assert(std::is_same_v<
        decltype(std::declval<const LimenEditor::EditorSession &>().GetConfiguration()),
        const Limen::ProjectConfiguration &
    >);
    static_assert(std::is_same_v<
        decltype(std::declval<const LimenEditor::EditorSession &>().GetAssetRegistry()),
        const Limen::AssetRegistry &
    >);
    static_assert(std::is_same_v<
        decltype(std::declval<const LimenEditor::EditorSession &>().GetScene()),
        const Limen::Scene &
    >);
    // 项目会话必须同时拥有注册表，避免构造出 GetAssetRegistry 无法安全使用的会话。
    static_assert(!std::is_constructible_v<LimenEditor::EditorSession, Limen::ProjectConfiguration>);

    constexpr Limen::AssetID kAssetID{0x0011223344556677ULL, 0x8899aabbccddeeffULL};

    // 测试仅清理自己成功创建的临时目录，不碰仓库中的项目或资产。
    struct TemporaryProject
    {
        fs::path Root;

        TemporaryProject()
        {
            const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
            for (int attempt = 0; attempt < 100; ++attempt)
            {
                const auto candidate = fs::temp_directory_path() /
                    ("limen-editor-session-test-" + std::to_string(stamp) + "-" + std::to_string(attempt));
                std::error_code error;
                if (fs::create_directory(candidate, error))
                {
                    Root = candidate;
                    return;
                }
                if (error)
                    throw fs::filesystem_error("Cannot create test directory", candidate, error);
            }
            throw std::runtime_error("Cannot reserve a unique test directory");
        }

        ~TemporaryProject()
        {
            if (!Root.empty())
            {
                std::error_code ignored;
                fs::remove_all(Root, ignored);
            }
        }

        TemporaryProject(const TemporaryProject &) = delete;
        TemporaryProject &operator=(const TemporaryProject &) = delete;
    };

    struct CurrentPathGuard
    {
        fs::path Original = fs::current_path();

        explicit CurrentPathGuard(const fs::path &replacement)
        {
            fs::current_path(replacement);
        }

        ~CurrentPathGuard()
        {
            std::error_code ignored;
            fs::current_path(Original, ignored);
        }

        CurrentPathGuard(const CurrentPathGuard &) = delete;
        CurrentPathGuard &operator=(const CurrentPathGuard &) = delete;
    };

    LimenEditor::EditorSession MakeSession(Limen::ProjectConfiguration configuration)
    {
        // 注册表由会话独占；先用配置中的绝对资产目录加载，再移动配置。
        auto registry = Limen::CreateScope<Limen::AssetRegistry>(configuration.AssetRootAbsolute);
        Limen::AssetRegistryError error;
        if (!registry->TryLoad(error))
            throw std::runtime_error("Cannot load test asset registry: " +
                                     std::string(error.Message.c_str()));
        return LimenEditor::EditorSession(std::move(configuration), std::move(registry));
    }

    LimenEditor::EditorSession LoadSession(const fs::path &projectFile,
                                          const fs::path &unrelatedDirectory)
    {
        CurrentPathGuard cwd(unrelatedDirectory);
        Limen::ProjectConfiguration configuration;
        Limen::ProjectConfigurationError error;
        if (!Limen::TryLoadProjectConfiguration(projectFile, configuration, error))
            throw std::runtime_error("Cannot load test project: " + std::string(error.Message.c_str()));

        // configuration 在函数返回时销毁；会话必须独立拥有配置和已加载的注册表。
        return MakeSession(std::move(configuration));
    }

    bool Check(const char *name, const bool passed)
    {
        if (!passed)
            std::cerr << "FAIL: " << name << '\n';
        return passed;
    }

    glm::mat4 Translation(const float x, const float y, const float z)
    {
        return glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z));
    }

    bool MatchesTransform(const glm::mat4 &actual, const glm::mat4 &expected)
    {
        for (int column = 0; column < 4; ++column)
        {
            for (int row = 0; row < 4; ++row)
            {
                if (actual[column][row] != expected[column][row])
                    return false;
            }
        }
        return true;
    }

    // 仅作为 CPU 侧资源身份标记，测试不会解引用。
    Limen::Ref<Limen::Mesh> MakeMeshToken()
    {
        return Limen::Ref<Limen::Mesh>(
            reinterpret_cast<Limen::Mesh *>(std::uintptr_t{1}),
            [](Limen::Mesh *) {});
    }

    Limen::Ref<Limen::Material> MakeMaterialToken()
    {
        return Limen::Ref<Limen::Material>(
            reinterpret_cast<Limen::Material *>(std::uintptr_t{2}),
            [](Limen::Material *) {});
    }

    bool TestActiveSceneContract(const Limen::ProjectConfiguration &configuration)
    {
        // 会话独占活动场景；CreateObject 只把稳定 ID 暴露给调用方。
        LimenEditor::EditorSession session = MakeSession(configuration);

        const Limen::SceneObjectID first = session.CreateObject();
        bool passed = Check("session creates a valid scene object ID", first.isValid());

        Limen::SceneObjectHandle found{};
        passed &= Check("session scene contains the created ID",
                        session.GetScene().TryFindObject(first, found));
        passed &= Check("created object is alive in the session scene",
                        found.IsValid() && session.GetScene().IsObjectAlive(found));

        const Limen::SceneObjectID second = session.CreateObject();
        passed &= Check("second created object has a distinct valid ID",
                        second.isValid() && !(second == first));

        return passed;
    }

    bool TestSelectionContract(const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);

        const Limen::SceneObjectID first = session.CreateObject();
        bool passed = Check("created object becomes selected", first.isValid());
        passed &= Check("session reports created object as selected",
                        session.GetSelectedObjectID() == first);
        passed &= Check("IsObjectSelected agrees for created object",
                        session.IsObjectSelected(first));

        const Limen::SceneObjectID second = session.CreateObject();
        passed &= Check("newest object takes over selection",
                        session.GetSelectedObjectID() == second);
        passed &= Check("previous object is no longer selected",
                        !session.IsObjectSelected(first));
        passed &= Check("IsObjectSelected agrees for newest object",
                        session.IsObjectSelected(second));

        passed &= Check("selecting a live object succeeds",
                        session.SelectObject(first));
        passed &= Check("selection switches back",
                        session.GetSelectedObjectID() == first &&
                        !session.IsObjectSelected(second));

        // 选择失效 ID 必须失败，并且不能改变当前选择。
        const Limen::SceneObjectID stale{
            0xDEADBEEFDEADBEEFULL,
            0xDEADBEEFDEADBEEFULL
        };
        passed &= Check("selecting a stale ID is rejected",
                        !session.SelectObject(stale));
        passed &= Check("failed select keeps previous selection",
                        session.GetSelectedObjectID() == first);

        session.ClearSelection();
        passed &= Check("clear selection yields invalid ID",
                        !session.GetSelectedObjectID().isValid());
        passed &= Check("no object is selected after clear",
                        !session.IsObjectSelected(first) &&
                        !session.IsObjectSelected(second));

        passed &= Check("selection works again after clear",
                        session.SelectObject(second) &&
                        session.GetSelectedObjectID() == second);

        return passed;
    }

    bool TestDirtyAndDeleteContract(const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);

        bool passed = Check("fresh session is not dirty", !session.IsDirty());

        const Limen::SceneObjectID first = session.CreateObject();
        passed &= Check("creating an object marks the session dirty",
                        first.isValid() && session.IsDirty());

        session.ClearDirty();
        passed &= Check("ClearDirty resets dirty state", !session.IsDirty());

        // 无选择时编辑必须失败，且不能改脏位、不能改 out 参数。
        session.ClearSelection();
        Limen::SceneTransform sentinelTransform;
        sentinelTransform.Location = {90.0f, 91.0f, 92.0f};
        const glm::mat4 sentinel = sentinelTransform.ToMatrix();
        glm::mat4 out = sentinel;
        passed &= Check("transform query fails without selection",
                        !session.TryGetSelectedObjectTransform(out));
        passed &= Check("failed transform query preserves out",
                        MatchesTransform(out, sentinel));
        passed &= Check("failed edit keeps session clean",
                        !session.SetSelectedObjectTransform(
                            Limen::SceneTransform{
                                .Location = {1.0f, 2.0f, 3.0f}}) &&
                        !session.IsDirty());

        // 选中后编辑：成功、可读回、置脏。
        passed &= Check("reselect first object", session.SelectObject(first));
        Limen::SceneTransform movedTransform;
        movedTransform.Location = {4.0f, 5.0f, 6.0f};
        const glm::mat4 moved = movedTransform.ToMatrix();
        passed &= Check("selected object accepts transform",
                        session.SetSelectedObjectTransform(movedTransform));
        passed &= Check("editing marks the session dirty", session.IsDirty());
        out = glm::mat4(0.0f);
        passed &= Check("edited transform can be read back",
                        session.TryGetSelectedObjectTransform(out));
        passed &= Check("read-back transform matches edit",
                        MatchesTransform(out, moved));

        // 删除当前选中对象：成功、置脏、清选择、旧 ID 失效。
        const Limen::SceneObjectID second = session.CreateObject();
        session.ClearDirty();
        passed &= Check("delete selected object succeeds",
                        session.DeleteObject(second));
        passed &= Check("deleting marks the session dirty", session.IsDirty());
        passed &= Check("deleted object is no longer selected",
                        !session.GetSelectedObjectID().isValid() &&
                        !session.IsObjectSelected(second));
        passed &= Check("deleted ID can no longer be selected",
                        !session.SelectObject(second));

        // 删除未选中对象：选择保持、仍置脏。
        session.ClearDirty();
        passed &= Check("select survivor", session.SelectObject(first));
        const Limen::SceneObjectID victim = session.CreateObject();
        passed &= Check("switch selection back to survivor",
                        session.SelectObject(first));
        session.ClearDirty();
        passed &= Check("delete non-selected object succeeds",
                        session.DeleteObject(victim));
        passed &= Check("deleting non-selected object keeps selection",
                        session.GetSelectedObjectID() == first);
        passed &= Check("delete marks dirty again", session.IsDirty());

        // 删除失效 ID：失败且不改脏位。
        session.ClearDirty();
        passed &= Check("deleting a stale ID fails", !session.DeleteObject(victim));
        passed &= Check("failed delete keeps session clean", !session.IsDirty());

        return passed;
    }

    bool TestRenderableObjectContract(
        const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);
        const auto mesh = MakeMeshToken();
        const auto material = MakeMaterialToken();

        const Limen::SceneObjectID id =
            session.CreateRenderableObject(mesh, material);
        bool passed = Check("renderable object ID is valid", id.isValid());
        passed &= Check("renderable object is selected",
                        session.GetSelectedObjectID() == id);
        passed &= Check("creating renderable object marks dirty",
                        session.IsDirty());

        int visits = 0;
        session.GetScene().ForEachRenderableObject(
            [&](const Limen::SceneObjectHandle &,
                const Limen::SceneObjectID &visitedID,
                const Limen::Ref<Limen::Mesh> &meshResource,
                const Limen::Ref<Limen::Material> &materialResource,
                const glm::mat4 &transform)
            {
                ++visits;
                passed &= Check("renderable traversal ID matches",
                                visitedID == id);
                passed &= Check("renderable traversal mesh matches",
                                meshResource == mesh);
                passed &= Check("renderable traversal material matches",
                                materialResource == material);
                passed &= Check("renderable object starts at identity",
                                MatchesTransform(transform, glm::mat4{1.0f}));
            });
        passed &= Check("one renderable object is visited", visits == 1);

        passed &= Check("empty renderable mesh is rejected",
                        !session.CreateRenderableObject({}, material).isValid());
        passed &= Check("empty renderable material is rejected",
                        !session.CreateRenderableObject(mesh, {}).isValid());

        session.ClearDirty();
        passed &= Check("delete renderable object succeeds",
                        session.DeleteObject(id));
        passed &= Check("deleting renderable clears selection",
                        !session.GetSelectedObjectID().isValid());
        passed &= Check("deleting renderable marks dirty", session.IsDirty());

        visits = 0;
        session.GetScene().ForEachRenderableObject(
            [&](const Limen::SceneObjectHandle &,
                const Limen::SceneObjectID &,
                const Limen::Ref<Limen::Mesh> &,
                const Limen::Ref<Limen::Material> &,
                const glm::mat4 &)
            {
                ++visits;
            });
        passed &= Check("deleted renderable is not visited", visits == 0);
        return passed;
    }

    bool TestMultiSelectionContract(
        const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);

        const Limen::SceneObjectID first = session.CreateObject();
        const Limen::SceneObjectID second = session.CreateObject();
        const Limen::SceneObjectID third = session.CreateObject();

        bool passed = Check("create selects newest object only",
                            session.GetSelectedObjectCount() == 1 &&
                            session.GetSelectedObjectID() == third);

        passed &= Check("select replaces multi selection",
                        session.SelectObject(first) &&
                        session.GetSelectedObjectCount() == 1 &&
                        session.GetSelectedObjectID() == first);

        passed &= Check("toggle adds second object",
                        session.ToggleObjectSelection(second) &&
                        session.GetSelectedObjectCount() == 2 &&
                        session.IsObjectSelected(first) &&
                        session.IsObjectSelected(second));
        passed &= Check("multi selection has no single ID",
                        !session.GetSelectedObjectID().isValid());

        passed &= Check("toggle removes first object",
                        session.ToggleObjectSelection(first) &&
                        session.GetSelectedObjectCount() == 1 &&
                        session.GetSelectedObjectID() == second);

        Limen::LArray<Limen::SceneObjectID> range;
        range.push_back(first);
        range.push_back(second);
        range.push_back(Limen::SceneObjectID{
            0xDEADBEEFDEADBEEFULL,
            0xDEADBEEFDEADBEEFULL
        });
        passed &= Check("range selection keeps valid IDs",
                        session.SelectObjects(range) &&
                        session.GetSelectedObjectCount() == 2 &&
                        session.IsObjectSelected(first) &&
                        session.IsObjectSelected(second));

        passed &= Check("multi selection rejects transform edit",
                        !session.SetSelectedObjectTransform(
                            Limen::SceneTransform{
                                .Location = {1.0f, 2.0f, 3.0f}}));

        glm::mat4 out = Translation(9.0f, 9.0f, 9.0f);
        passed &= Check("multi selection rejects transform query",
                        !session.TryGetSelectedObjectTransform(out) &&
                        MatchesTransform(out, Translation(9.0f, 9.0f, 9.0f)));

        session.ClearSelection();
        passed &= Check("clear removes all selection",
                        session.GetSelectedObjectCount() == 0);

        passed &= Check("restore range selection",
                        session.SelectObjects(range));
        passed &= Check("delete removes object from selection",
                        session.DeleteObject(first) &&
                        session.GetSelectedObjectCount() == 1 &&
                        session.IsObjectSelected(second));

        passed &= Check("select single after deletion",
                        session.SelectObject(third) &&
                        session.GetSelectedObjectID() == third);
        return passed;
    }

    bool TestAssetSelectionContract(
        const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);

        bool passed = Check("fresh session has no asset selection",
                            !session.GetSelectedAssetID().isValid());
        passed &= Check("select existing asset",
                        session.SelectAsset(kAssetID));
        passed &= Check("asset selection is retained",
                        session.GetSelectedAssetID() == kAssetID &&
                        session.IsAssetSelected(kAssetID));

        const Limen::SceneObjectID object = session.CreateObject();
        passed &= Check("scene selection does not affect asset selection",
                        session.GetSelectedAssetID() == kAssetID);

        const Limen::AssetID stale{
            0xDEADBEEFDEADBEEFULL,
            0xDEADBEEFDEADBEEFULL
        };
        passed &= Check("stale asset is rejected",
                        !session.SelectAsset(stale) &&
                        session.GetSelectedAssetID() == kAssetID);

        session.ClearAssetSelection();
        passed &= Check("asset selection can be cleared",
                        !session.GetSelectedAssetID().isValid());
        passed &= Check("asset selection does not affect scene selection",
                        session.GetSelectedObjectID() == object);
        return passed;
    }

    bool TestBatchDeletionContract(
        const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);

        const Limen::SceneObjectID first = session.CreateObject();
        const Limen::SceneObjectID second = session.CreateObject();
        const Limen::SceneObjectID third = session.CreateObject();

        Limen::LArray<Limen::SceneObjectID> selection;
        selection.push_back(first);
        selection.push_back(second);

        bool passed = Check("selection contains two objects",
                            session.SelectObjects(selection) &&
                            session.GetSelectedObjectCount() == 2);

        session.ClearDirty();
        passed &= Check("batch delete succeeds",
                        session.DeleteSelectedObjects());
        passed &= Check("batch delete clears selection",
                        session.GetSelectedObjectCount() == 0);
        passed &= Check("batch delete marks session dirty",
                        session.IsDirty());
        passed &= Check("deleted objects cannot be reselected",
                        !session.SelectObject(first) &&
                        !session.SelectObject(second));
        passed &= Check("unselected object survives batch delete",
                        session.SelectObject(third));

        session.ClearSelection();
        session.ClearDirty();
        passed &= Check("empty selection cannot delete",
                        !session.DeleteSelectedObjects() &&
                        !session.IsDirty());

        passed &= Check("single selected object deletes",
                        session.SelectObject(third) &&
                        session.DeleteSelectedObjects());
        passed &= Check("single delete clears selection",
                        session.GetSelectedObjectCount() == 0);
        return passed;
    }

    bool TestRenderableTransformContract(
        const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);
        const auto mesh = MakeMeshToken();
        const auto material = MakeMaterialToken();
        Limen::SceneTransform movedTRS;
        movedTRS.Location = {2.0f, 3.0f, 4.0f};
        const glm::mat4 moved = movedTRS.ToMatrix();

        const Limen::SceneObjectID id =
            session.CreateRenderableObject(mesh, material, movedTRS);
        bool passed = Check("renderable with transform is valid", id.isValid());

        int visits = 0;
        session.GetScene().ForEachRenderableObject(
            [&](const Limen::SceneObjectHandle &,
                const Limen::SceneObjectID &visitedID,
                const Limen::Ref<Limen::Mesh> &,
                const Limen::Ref<Limen::Material> &,
                const glm::mat4 &transform)
            {
                if (!(visitedID == id))
                    return;
                ++visits;
                passed &= Check("renderable keeps supplied transform",
                                MatchesTransform(transform, moved));
            });
        passed &= Check("transformed renderable is visited once", visits == 1);

        glm::mat4 out{1.0f};
        passed &= Check("selected transform can be read back",
                        session.TryGetSelectedObjectTransform(out) &&
                        MatchesTransform(out, moved));

        glm::mat4 byID{1.0f};
        passed &= Check("transform by stable ID matches",
                        session.TryGetObjectTransform(id, byID) &&
                        MatchesTransform(byID, moved));

        Limen::SceneTransform authoring{};
        passed &= Check("authoring transform by stable ID matches",
                        session.TryGetObjectTransform(id, authoring));
        passed &= Check("authoring transform keeps location",
                        std::abs(authoring.Location.x - 2.0f) <= 1.0e-5f &&
                        std::abs(authoring.Location.y - 3.0f) <= 1.0e-5f &&
                        std::abs(authoring.Location.z - 4.0f) <= 1.0e-5f);

        const Limen::SceneObjectID stale{
            0xDEADBEEFDEADBEEFULL,
            0xDEADBEEFDEADBEEFULL
        };
        glm::mat4 untouched = Translation(9.0f, 9.0f, 9.0f);
        passed &= Check("stale ID cannot read transform",
                        !session.TryGetObjectTransform(stale, untouched) &&
                        MatchesTransform(untouched,
                                         Translation(9.0f, 9.0f, 9.0f)));

        session.ClearDirty();
        Limen::SceneTransform updated;
        updated.Location = {5.0f, 6.0f, 7.0f};
        passed &= Check("selected authoring transform can be changed",
                        session.SetSelectedObjectTransform(updated));
        passed &= Check("authoring transform change marks session dirty",
                        session.IsDirty());
        passed &= Check("selected authoring transform can be read",
                        session.TryGetSelectedObjectTransform(authoring) &&
                        std::abs(authoring.Location.x - 5.0f) <= 1.0e-5f &&
                        std::abs(authoring.Location.y - 6.0f) <= 1.0e-5f &&
                        std::abs(authoring.Location.z - 7.0f) <= 1.0e-5f);
        passed &= Check("authoring transform synchronizes matrix cache",
                        session.TryGetSelectedObjectTransform(out) &&
                        MatchesTransform(out, updated.ToMatrix()));
        return passed;
    }

    bool TestTransformRenderPreview(const Limen::ProjectConfiguration &configuration)
    {
        auto session = MakeSession(configuration);
        Limen::SceneTransform original;
        original.Location = {2.0f, 3.0f, 4.0f};
        const auto id = session.CreateRenderableObject(MakeMeshToken(), MakeMaterialToken(), original);
        bool passed = Check("preview test creates a renderable object", id.isValid());
        session.ClearDirty();

        // 渲染回调从真实遍历入口读取候选矩阵，覆盖平移、旋转与缩放。
        auto preview = original;
        preview.Location.x += 1.0f;
        preview.Rotation = glm::angleAxis(0.5f, glm::vec3{0.0f, 1.0f, 0.0f});
        preview.Scale = {1.0f, 1.5f, 2.0f};
        int rendered = 0;
        passed &= Check("valid preview executes synchronous render callback",
                        session.WithObjectTransformPreview(id, original, preview, [&](const Limen::Scene &scene)
                        {
                            scene.ForEachRenderableObject(
                                [&](const auto &, const Limen::SceneObjectID &visibleID,
                                    const auto &, const auto &, const glm::mat4 &world)
                                {
                                    ++rendered;
                                    passed &= Check("render traversal observes preview transform",
                                                    visibleID == id && MatchesTransform(world, preview.ToMatrix()));
                                });
                        }) && rendered == 1);

        glm::mat4 actual{1.0f};
        passed &= Check("frame restores authoring transform and preserves undo and dirty state",
                        session.TryGetObjectTransform(id, actual) && MatchesTransform(actual, original.ToMatrix()) &&
                        !session.UndoTransformEdit() && !session.IsDirty());

        auto nonFinite = preview;
        nonFinite.Scale.x = std::numeric_limits<float>::infinity();
        bool renderedRejectedPreview = false;
        const auto countRejectedPreview = [&](const Limen::Scene &) { renderedRejectedPreview = true; };
        passed &= Check("stale or invalid preview does not call render callback",
                        !session.WithObjectTransformPreview({}, original, preview, countRejectedPreview) &&
                        !session.WithObjectTransformPreview(id, preview, original, countRejectedPreview) &&
                        !session.WithObjectTransformPreview(id, original, nonFinite, countRejectedPreview) &&
                        !renderedRejectedPreview);

        struct RenderFailure {};
        bool threw = false;
        try
        {
            static_cast<void>(session.WithObjectTransformPreview(id, original, preview,
                [](const Limen::Scene &) { throw RenderFailure{}; }));
        }
        catch (const RenderFailure &)
        {
            threw = true;
        }
        passed &= Check("exception restores original transform and dirty state",
                        threw && session.TryGetObjectTransform(id, actual) &&
                        MatchesTransform(actual, original.ToMatrix()) && !session.IsDirty());

        // 模拟松手提交。一次撤销应回到手势起点，而非上一帧预览。
        passed &= Check("committed drag adds one undo entry after previewing",
                        session.CommitSelectedObjectTransform(preview) && session.IsDirty() &&
                        session.UndoTransformEdit() && session.TryGetObjectTransform(id, actual) &&
                        MatchesTransform(actual, original.ToMatrix()) && !session.UndoTransformEdit());
        passed &= Check("redo restores the final drag result",
                        session.RedoTransformEdit() && session.TryGetObjectTransform(id, actual) &&
                        MatchesTransform(actual, preview.ToMatrix()));
        return passed;
    }

    bool TestRenderableGroupContract(
        const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);
        const auto mesh = MakeMeshToken();
        const auto material = MakeMaterialToken();

        Limen::LArray<Limen::SceneRenderObject> parts;
        parts.push_back(Limen::SceneRenderObject{
            mesh, material, Translation(1.0f, 0.0f, 0.0f)});
        parts.push_back(Limen::SceneRenderObject{
            mesh, material, Translation(0.0f, 2.0f, 0.0f)});

        const Limen::SceneObjectID id =
            session.CreateRenderableObjectGroup(parts);
        bool passed = Check("renderable group creates one object ID",
                            id.isValid());
        passed &= Check("renderable group is single selection",
                        session.GetSelectedObjectCount() == 1 &&
                        session.GetSelectedObjectID() == id);

        int visits = 0;
        session.GetScene().ForEachRenderableObject(
            [&](const Limen::SceneObjectHandle &,
                const Limen::SceneObjectID &visitedID,
                const Limen::Ref<Limen::Mesh> &,
                const Limen::Ref<Limen::Material> &,
                const glm::mat4 &)
            {
                if (visitedID == id)
                    ++visits;
            });
        passed &= Check("renderable group exposes both components",
                        visits == 2);
        return passed;
    }

    bool TestObjectLabelContract(
        const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);
        const auto mesh = MakeMeshToken();
        const auto material = MakeMaterialToken();

        Limen::LArray<Limen::SceneRenderObject> parts;
        parts.push_back(Limen::SceneRenderObject{
            mesh, material, glm::mat4{1.0f}});

        const Limen::SceneObjectID id =
            session.CreateRenderableObjectGroup(
                parts,
                Limen::SceneTransform{},
                "TestCube");
        bool passed = Check("labeled group is created", id.isValid());

        Limen::LString label;
        passed &= Check("created group exposes initial label",
                        session.TryGetObjectLabel(id, label) &&
                        label == "TestCube");

        session.ClearDirty();
        passed &= Check("label can be changed",
                        session.SetObjectLabel(id, "场景对象"));
        passed &= Check("label change marks session dirty",
                        session.IsDirty());
        passed &= Check("changed label can be read",
                        session.TryGetObjectLabel(id, label) &&
                        label == "场景对象");

        const Limen::SceneObjectID stale{
            0xDEADBEEFDEADBEEFULL,
            0xDEADBEEFDEADBEEFULL
        };
        Limen::LString untouched("keep");
        passed &= Check("stale ID cannot read label",
                        !session.TryGetObjectLabel(stale, untouched));
        passed &= Check("failed label query preserves output",
                        untouched == "keep");
        return passed;
    }

    bool TestObjectComponentTraversalContract(
        const Limen::ProjectConfiguration &configuration)
    {
        LimenEditor::EditorSession session = MakeSession(configuration);
        const Limen::SceneObjectID id = session.CreateObject();

        Limen::SceneObjectComponent component;
        component.Data = Limen::PrimitiveRendererComponent{
            .Primitive = Limen::PrimitiveType::Cube
        };
        const Limen::SceneComponentID componentID =
            session.AddObjectComponent(id, component);
        bool passed = Check(
            "session adds authoring component",
            componentID.isValid());

        std::uint32_t visits = 0;
        session.ForEachObjectComponent(
            id,
            [&](const Limen::SceneObjectComponent &visited)
            {
                ++visits;
                passed &= Check(
                    "session component traversal preserves ID",
                    visited.ID == componentID);
                passed &= Check(
                    "session component traversal preserves kind",
                    Limen::GetSceneComponentKind(visited) ==
                    Limen::SceneComponentKind::PrimitiveRenderer);
                const auto *primitive =
                    std::get_if<Limen::PrimitiveRendererComponent>(
                        &visited.Data);
                passed &= Check(
                    "session component traversal preserves data",
                    primitive &&
                    primitive->Primitive == Limen::PrimitiveType::Cube);
            });
        passed &= Check("session component traversal visits once",
                        visits == 1);

        const Limen::SceneObjectID stale{
            0xDEADBEEFDEADBEEFULL,
            0xDEADBEEFDEADBEEFULL
        };
        visits = 0;
        session.ForEachObjectComponent(
            stale,
            [&](const Limen::SceneObjectComponent &)
            {
                ++visits;
            });
        passed &= Check("stale object ID exposes no components",
                        visits == 0);
        return passed;
    }

    bool TestDetailsTransformInput(const Limen::ProjectConfiguration &configuration)
    {
        using LimenEditor::DetailsTransformField;
        using LimenEditor::GetDetailsTransformValues;
        using LimenEditor::TryApplyDetailsTransformAxisInput;
        auto session = MakeSession(configuration);
        const auto id = session.CreateObject();
        Limen::SceneTransform transform;
        bool passed = Check("Details uses the selected object's transform",
                            id.isValid() && session.TryGetSelectedObjectTransform(transform));

        transform.Location = {1.5f, -2.0f, 7.0f};
        transform.Rotation = glm::quat(glm::radians(glm::vec3{10.0f, 20.0f, -30.0f}));
        transform.Scale = {2.0f, 1.0f, 3.0f};
        passed &= Check("prepare distinct transform axes",
                        session.SetSelectedObjectTransform(transform));
        session.ClearDirty();

        const auto original = transform;
        passed &= Check("Details displays world location in centimeters",
                        GetDetailsTransformValues(DetailsTransformField::Location, original) ==
                        glm::dvec3{150.0, -200.0, 700.0});

        auto fractional = original;
        passed &= Check("Details converts fractional centimeters back to world units",
                        TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 0, "0.1", fractional) &&
                        fractional.Location == glm::vec3{0.001f, -2.0f, 7.0f});

        passed &= Check("Details edits a single location axis with centimeter exponent input",
                        TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 2, "3e3", transform) &&
                        transform.Location == glm::vec3{1.5f, -2.0f, 30.0f} &&
                        transform.Rotation == original.Rotation && transform.Scale == original.Scale);
        passed &= Check("Details rejects incomplete, surplus, and non-finite input",
                        !TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 1, "", transform) &&
                        !TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 1, "-", transform) &&
                        !TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 1, "1 2", transform) &&
                        !TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 1, "1, 2", transform) &&
                        !TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 1, "inf", transform) &&
                        !TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 1, "4e40", transform) &&
                        !TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 1, "1e90", transform) &&
                        !TryApplyDetailsTransformAxisInput(DetailsTransformField::Location, 3, "3", transform) &&
                        transform.Location == glm::vec3{1.5f, -2.0f, 30.0f});
        passed &= Check("Details commits changed location and marks the scene dirty",
                        session.CommitSelectedObjectTransform(transform) && session.IsDirty());

        const glm::quat expectedRotation = glm::quat(glm::radians(glm::vec3{10.0f, 90.0f, -30.0f}));
        passed &= Check("Details rotates one axis in degrees and preserves the other two",
                        TryApplyDetailsTransformAxisInput(DetailsTransformField::Rotation, 1, "450", transform) &&
                        std::abs(glm::dot(transform.Rotation, expectedRotation)) > 1.0f - 1.0e-5f &&
                        session.CommitSelectedObjectTransform(transform));

        const glm::quat editedRotation = transform.Rotation;
        passed &= Check("Details edits a single scale axis through the normal editor edit path",
                        TryApplyDetailsTransformAxisInput(DetailsTransformField::Scale, 0, ".5", transform) &&
                        transform.Scale == glm::vec3{0.5f, 1.0f, 3.0f} &&
                        session.CommitSelectedObjectTransform(transform));
        passed &= Check("undo affects only the last Details edit",
                        session.UndoTransformEdit() && session.TryGetSelectedObjectTransform(transform) &&
                        transform.Scale == original.Scale && transform.Rotation == editedRotation &&
                        transform.Location == glm::vec3{1.5f, -2.0f, 30.0f});
        passed &= Check("redo restores the edited Details axis", session.RedoTransformEdit());

        const auto snapshot = Limen::CaptureSceneDocument(session.GetScene(), "Transform edit");
        passed &= Check("Details edits appear in the document snapshot",
                        snapshot.Objects.getSize() == 1 && snapshot.Objects[0].ID == id &&
                        snapshot.Objects[0].Transform.Location == glm::vec3{1.5f, -2.0f, 30.0f} &&
                        snapshot.Objects[0].Transform.Scale == glm::vec3{0.5f, 1.0f, 3.0f});
        return passed;
    }

    bool TestScenePersistenceContract(const Limen::ProjectConfiguration &configuration)
    {
        auto session = MakeSession(configuration);
        const auto objectID = session.CreateObject();
        Limen::SceneTransform transform;
        transform.Location = {2.0f, -3.0f, 7.0f};
        Limen::SceneObjectComponent component;
        component.LocalTransform.Location = {0.0f, 1.0f, 0.0f};
        component.Data = Limen::PointLightComponent{.Intensity = 4.0f};
        const auto componentID = session.AddObjectComponent(objectID, component);
        bool passed = Check("prepare an edited scene", objectID.isValid() && componentID.isValid() &&
                            session.SetSelectedObjectTransform(transform) &&
                            session.SetObjectLabel(objectID, "初始光源"));

        Limen::SceneFileError error;
        passed &= Check("save requires an associated path",
                        !session.TrySaveScene(error) && error.Code == Limen::SceneFileErrorCode::FileAccess &&
                        session.GetScenePath().empty() && session.GetSceneDisplayName().empty() && session.IsDirty());

        const auto projectRoot = configuration.ProjectFile.parent_path();
        const auto scenePath = projectRoot / fs::path(u8"入口场景.lscene");
        passed &= Check("first Save As commits path and UTF-8 title",
                        session.TrySaveSceneAs(scenePath, error) && session.GetScenePath() == scenePath &&
                        session.GetSceneDisplayName() == "入口场景" && !session.IsDirty() &&
                        session.GetSelectedObjectID() == objectID &&
                        session.GetActiveSceneLabel() == "入口场景");

        passed &= Check("save writes later edits to the associated scene",
                        session.SetObjectLabel(objectID, "已修改光源") && session.IsDirty() &&
                        session.TrySaveScene(error) && !session.IsDirty());

        auto reopened = MakeSession(configuration);
        Limen::LString label;
        Limen::SceneTransform restoredTransform;
        passed &= Check("save and reopen restore object identity, label, and transform",
                        reopened.TryOpenScene(scenePath, {}, error) &&
                        reopened.TryGetObjectLabel(objectID, label) && label == "已修改光源" &&
                        reopened.TryGetObjectTransform(objectID, restoredTransform) &&
                        MatchesTransform(restoredTransform.ToMatrix(), transform.ToMatrix()) &&
                        reopened.GetSelectedObjectCount() == 0 && !reopened.IsDirty());
        bool restoredComponent = false;
        reopened.ForEachObjectComponent(objectID, [&](const Limen::SceneObjectComponent &saved)
        {
            const auto *light = std::get_if<Limen::PointLightComponent>(&saved.Data);
            restoredComponent |= saved.ID == componentID && light && light->Intensity == 4.0f &&
                                 MatchesTransform(saved.LocalTransform.ToMatrix(), component.LocalTransform.ToMatrix());
        });
        passed &= Check("save and reopen restore authoring component", restoredComponent);

        const auto copyPath = projectRoot / "Copy.lscene";
        Limen::SceneDocument copiedDocument;
        passed &= Check("later Save As preserves the authored title and associates the copy",
                        session.TrySaveSceneAs(copyPath, error) && session.GetScenePath() == copyPath &&
                        Limen::TryLoadSceneFile(copyPath, copiedDocument, error) &&
                        copiedDocument.DisplayName == "入口场景");

        const auto failedPath = projectRoot / "missing-parent" / "Failed.lscene";
        passed &= Check("failed Save As preserves current association and edits",
                        session.SetObjectLabel(objectID, "未保存光源") &&
                        !session.TrySaveSceneAs(failedPath, error) && error.File == failedPath &&
                        error.Code == Limen::SceneFileErrorCode::FileAccess &&
                        session.GetScenePath() == copyPath && session.GetSceneDisplayName() == "入口场景" &&
                        session.IsDirty() && session.GetSelectedObjectID() == objectID &&
                        session.TryGetObjectLabel(objectID, label) && label == "未保存光源");

        passed &= Check("select a project asset before creating a new scene", session.SelectAsset(kAssetID));
        session.NewScene();
        passed &= Check("new scene clears scene state and retains project asset selection",
                        session.GetScenePath().empty() && session.GetSceneDisplayName().empty() &&
                        !session.IsDirty() && session.GetSelectedObjectCount() == 0 &&
                        !session.TryGetObjectLabel(objectID, label) && session.GetSelectedAssetID() == kAssetID &&
                        session.GetActiveSceneLabel() == "Untitled");

        const auto unnamedPath = projectRoot / fs::path(u8"文件名回退.lscene");
        passed &= Check("scene tab falls back to the UTF-8 filename when the document has no title",
                        Limen::TrySaveSceneFile(unnamedPath, Limen::SceneDocument{}, error) &&
                        session.TryOpenScene(unnamedPath, {}, error) &&
                        session.GetActiveSceneLabel() == "文件名回退");
        return passed;
    }
}

int main()
{
    try
    {
        TemporaryProject project;
        fs::create_directory(project.Root / "assets");
        fs::create_directory(project.Root / "unrelated-cwd");
        const auto projectFile = project.Root / "Game1.lmproject";
        {
            std::ofstream output(projectFile, std::ios::binary | std::ios::trunc);
            output << "schema_version = 1\n"
                   << "project_id = \"d0360f3d-ef2e-41d3-a0b6-9bcc5940a539\"\n"
                   << "display_name = \"Editor Session Test\"\n"
                   << "asset_root = \"assets\"\n";
            if (!output)
                throw std::runtime_error("Cannot write test project file");
        }
        {
            std::ofstream asset(project.Root / "assets" / "brick.bin", std::ios::binary | std::ios::trunc);
            asset << "asset bytes";
            if (!asset)
                throw std::runtime_error("Cannot write test asset");
        }
        {
            std::ofstream sidecar(project.Root / "assets" / "brick.bin.lmmeta",
                                  std::ios::binary | std::ios::trunc);
            sidecar << "schema_version = 1\n"
                    << "asset_id = \"00112233-4455-6677-8899-aabbccddeeff\"\n";
            if (!sidecar)
                throw std::runtime_error("Cannot write test asset sidecar");
        }

        const auto session = LoadSession(projectFile, project.Root / "unrelated-cwd");
        const auto &configuration = session.GetConfiguration();
        bool passed = true;
        passed &= TestActiveSceneContract(configuration);
        passed &= TestSelectionContract(configuration);
        passed &= TestDirtyAndDeleteContract(configuration);
        passed &= TestRenderableObjectContract(configuration);
        passed &= TestMultiSelectionContract(configuration);
        passed &= TestAssetSelectionContract(configuration);
        passed &= TestBatchDeletionContract(configuration);
        passed &= TestRenderableTransformContract(configuration);
        passed &= TestTransformRenderPreview(configuration);
        passed &= TestRenderableGroupContract(configuration);
        passed &= TestObjectLabelContract(configuration);
        passed &= TestObjectComponentTraversalContract(configuration);
        passed &= TestDetailsTransformInput(configuration);
        passed &= TestScenePersistenceContract(configuration);
        passed &= Check("schema version retained", configuration.SchemaVersion == 1);
        passed &= Check("project ID retained",
                        configuration.ProjectID == "d0360f3d-ef2e-41d3-a0b6-9bcc5940a539");
        passed &= Check("display name retained", configuration.DisplayName == "Editor Session Test");
        passed &= Check("canonical project file retained",
                        configuration.ProjectFile == fs::canonical(projectFile));
        passed &= Check("relative asset root retained",
                        configuration.AssetRootRelative == fs::path("assets"));
        passed &= Check("canonical asset root retained",
                        configuration.AssetRootAbsolute == fs::canonical(project.Root / "assets"));

        Limen::AssetID foundID{};
        passed &= Check("session resolves sidecar asset path",
                        session.GetAssetRegistry().TryFindID("brick.bin", foundID));
        passed &= Check("session retains sidecar asset ID", foundID == kAssetID);
        Limen::AssetRecord foundRecord;
        passed &= Check("session resolves asset by ID",
                        session.GetAssetRegistry().TryFind(kAssetID, foundRecord));
        passed &= Check("session retains asset record",
                        foundRecord.ID == kAssetID &&
                        static_cast<std::string_view>(foundRecord.LogicalPath) == "brick.bin" &&
                        foundRecord.Status == Limen::AssetRecordStatus::Present);

        // 从另一个工作目录重开：资产身份只能来自项目 sidecar，不能依赖 CWD。
        const auto reopenedOriginal = LoadSession(projectFile, project.Root);
        Limen::AssetID reopenedID{};
        passed &= Check("reopened session resolves asset path",
                        reopenedOriginal.GetAssetRegistry().TryFindID("brick.bin", reopenedID));
        passed &= Check("asset ID survives session reopen from another cwd", reopenedID == kAssetID);

        // 新建项目与重新打开项目应形成同一份会话身份，且不依赖进程工作目录。
        const auto createdDirectory = project.Root / "Created";
        const auto createdProjectFile = createdDirectory / "Created.lmproject";
        Limen::ProjectConfiguration createdConfiguration;
        Limen::ProjectConfigurationError createError;
        bool didCreate = false;
        {
            CurrentPathGuard cwd(project.Root / "unrelated-cwd");
            didCreate = Limen::TryCreateProjectConfiguration(
                createdDirectory, "Created in Editor", createdConfiguration, createError);
        }
        if (!didCreate)
            std::cerr << "Create failure: " << createError.Message.c_str() << '\n';
        passed &= Check("project can be created before Editor session opens", didCreate);
        if (didCreate)
        {
            const auto createdSession = MakeSession(std::move(createdConfiguration));
            const auto reopenedSession = LoadSession(createdProjectFile, project.Root);
            const auto &created = createdSession.GetConfiguration();
            const auto &reopened = reopenedSession.GetConfiguration();
            passed &= Check("reopened Editor session keeps project identity",
                            reopened.ProjectID == created.ProjectID &&
                            reopened.DisplayName == created.DisplayName &&
                            reopened.ProjectFile == created.ProjectFile);
            passed &= Check("reopened Editor session keeps asset root",
                            reopened.AssetRootAbsolute == created.AssetRootAbsolute &&
                            reopened.AssetRootAbsolute == fs::canonical(createdDirectory / "assets"));
        }
        return passed ? 0 : 1;
    }
    catch (const std::exception &exception)
    {
        std::cerr << "FAIL: " << exception.what() << '\n';
        return 1;
    }
}
