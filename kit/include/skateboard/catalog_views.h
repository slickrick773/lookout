#pragma once
#include "skateboard/presentation.h"
namespace skateboard {
struct LauncherItem {ItemId id;const char* label;Action action;Availability state=Availability::Available;};
struct LauncherModel {const char* title;const LauncherItem* items;std::size_t count;std::array<ControlModel,2> footer;};
bool validateLauncher(const LauncherModel&);
class LauncherScreen final : public Screen {
public:
    explicit LauncherScreen(const LauncherModel& m):model_(m){}
    Control itemControl(Size,std::size_t slot) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:const LauncherModel& model_;
};
struct TaskModel {
    const char* title;const char* phase;const char* detail;
    uint32_t completed,total;Role progressRole=Role::Accent;
    std::array<ControlModel,2> footer{};
};
bool validateTask(const TaskModel&);
struct TaskLayout {Rect phase,detail,track,percentage;};
TaskLayout taskLayout(Size);
class TaskScreen final : public Screen {
public:
    explicit TaskScreen(const TaskModel& m):model_(m){}
    Rect progressBounds(Size) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:const TaskModel& model_;
};
enum class OperationPhase : uint8_t { Idle, Starting, Running, Stopping, Failed };
enum class ConnectionState : uint8_t { Unknown, Connecting, Connected, Disconnected, Error };
struct OperationModel {
    const char* title;OperationPhase phase;ConnectionState connection;
    const char* freshness;const char* detail;const char* error;
    uint32_t completed=0,total=0;
    std::array<ControlModel,2> controls{};
};
bool validateOperation(const OperationModel&);
struct OperationLayout {Rect phase,connection,freshness,detail,error,track,percentage;};
OperationLayout operationLayout(Size);
class OperationScreen final : public Screen {
public:
    explicit OperationScreen(const OperationModel& m):model_(m){}
    Control control(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:const OperationModel& model_;
};
struct DiagnosticFact {const char* label;const char* value;Role valueRole=Role::Text;};
struct DiagnosticsModel {const char* title;const DiagnosticFact* facts;std::size_t count;std::array<ControlModel,2> footer;};
bool validateDiagnostics(const DiagnosticsModel&);
class DiagnosticsScreen final : public Screen {
public:
    explicit DiagnosticsScreen(const DiagnosticsModel& m):model_(m){}
    Rect factBounds(Size,std::size_t slot) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:const DiagnosticsModel& model_;
};
// Cartesian presentation coordinates, supplied by the application. No acquisition
// or conversion of real-world positions. Out-of-range points are hidden.
struct SpatialPoint {
    ItemId id;int32_t x,y;const char* label;Action action;
    Availability state=Availability::Available;Role role=Role::Accent;
};
struct SpatialModel {
    const char* title;const SpatialPoint* points;std::size_t count;
    int32_t minimumX,maximumX,minimumY,maximumY;ItemId selected;
    std::array<ControlModel,2> footer;
};
bool validateSpatial(const SpatialModel&);
class SpatialScreen final : public Screen {
public:
    explicit SpatialScreen(const SpatialModel& m):model_(m){}
    Rect plotBounds(Size) const;
    Control pointControl(Size,std::size_t slot) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:const SpatialModel& model_;
};
// Opt-in dense presentation. A page exposes at most six keyed contacts plus
// two pager controls, keeping all selectable regions below the shared hit cap.
struct DenseContact {ItemId id;int32_t x,y;const char* label;Availability state;bool fresh;};
struct DenseSpatialModel {const char* title;const DenseContact* contacts;std::size_t count,first;ItemId selected;bool stale;std::array<ControlModel,2> pager;};
bool validateDenseSpatial(const DenseSpatialModel&);
class DenseSpatialScreen final:public Screen {
public: explicit DenseSpatialScreen(const DenseSpatialModel& m):model_(m){}
 Control contactControl(Size,std::size_t) const; Control pagerControl(Size,std::size_t) const;
 void paint(Painter&,Size,const Theme&) const override; HitList hits(Size) const override;
private: const DenseSpatialModel& model_;
};
struct FileEntry {
    ItemId id;const char* label;Action action;
    bool directory=false;Availability state=Availability::Available;
};
struct FileBrowserModel {
    const char* title;const char* path;const FileEntry* entries;std::size_t count;
    ItemId selected;std::array<ControlModel,2> footer;
};
bool validateFileBrowser(const FileBrowserModel&);
class FileBrowserScreen final : public Screen {
public:
    explicit FileBrowserScreen(const FileBrowserModel& m):model_(m){}
    Rect pathBounds(Size) const;
    Control entryControl(Size,std::size_t slot) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:const FileBrowserModel& model_;
};
// Bounded application-supplied map rectangles. The UI projects and clips geometry;
// acquisition, coordinate systems and view movement belong to the consumer.
struct ViewportFeature {
    ItemId id;int32_t x,y,width,height;const char* label;Action action;
    Availability state=Availability::Available;Role role=Role::Accent;
};
struct ViewportModel {
    const char* title;const ViewportFeature* features;std::size_t count;
    int32_t x,y,width,height;ItemId selected;std::array<ControlModel,2> footer;
};
bool validateViewport(const ViewportModel&);
class ViewportScreen final : public Screen {
public:
    explicit ViewportScreen(const ViewportModel& m):model_(m){}
    Rect plotBounds(Size) const;
    Control featureControl(Size,std::size_t slot) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:const ViewportModel& model_;
};
}
