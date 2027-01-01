#include "pch.h"
#include "EditorLink/Protocol/Messages.h"

#include "Core/Reflection/Reflect.h"

namespace SDEngine::RenderPipeline
{
    // 通信に載せる列挙型（EditorLink::RenderMode の値）。
    SDENGINE_ENUM(DrawMode, Shaded, Wireframe, ShadedWireframe)
    SDENGINE_ENUM(DebugViewMode, None, Albedo, Normal, Smoothness, Metallic, AmbientOcclusion, LightingOnly,
                  ShadowCascades, MotionVectors, TaaHistoryRejection)
}

namespace SDEngine::EditorLink
{
    SDENGINE_ENUM(HelloRejectCode, ProtocolMismatch, SchemaMismatch, BadSession)

    SDENGINE_ENUM(GizmoTool, Hand, Move, Rotate, Scale)
    SDENGINE_ENUM(GizmoPivot, Pivot, Center)
    SDENGINE_ENUM(GizmoSpace, Global, Local)
    SDENGINE_ENUM(PickMode, Entity, Depth)
    SDENGINE_ENUM(InputEventKind, KeyDown, KeyUp, MouseDown, MouseUp, MouseMove, MouseWheel, Reset, Advance)
    SDENGINE_ENUM(InputMouseButton, Left, Right, Middle)
    SDENGINE_ENUM(SyncReason, Connect, DigestMismatch, Rejected, SeqGap, AckStall, PlayStop, SceneOpen, SchemaReload,
                  Manual, DocumentReload)
    SDENGINE_ENUM(SyncFailCode, CountMismatch, DigestMismatch, BadEntity, BadDoc)
    SDENGINE_ENUM(RejectCode, UnknownEntity, UnknownComponent, UnknownField, BadValue, DuplicateGuid, HierarchyCycle,
                  UnknownType, EpochStale, Internal)
    SDENGINE_ENUM(ResyncReason, SeqGap, Rejected, EpochStale, InternalError)

    // 構造体は、使うメッセージより前に登録する。
    SDENGINE_STRUCT(BatchItem, SDENGINE_FIELD(type), SDENGINE_FIELD(body))
    SDENGINE_STRUCT(RejectedCommand, SDENGINE_FIELD(seq), SDENGINE_FIELD(code))
    SDENGINE_STRUCT(LogEntryMessage, SDENGINE_FIELD(level), SDENGINE_FIELD(time), SDENGINE_FIELD(category),
                    SDENGINE_FIELD(message), SDENGINE_FIELD(file), SDENGINE_FIELD(line), SDENGINE_FIELD(asset))
    SDENGINE_STRUCT(InputEventMessage, SDENGINE_FIELD(kind), SDENGINE_FIELD(button), SDENGINE_FIELD(key),
                    SDENGINE_FIELD(x), SDENGINE_FIELD(y), SDENGINE_FIELD(wheel), SDENGINE_FIELD(seconds),
                    SDENGINE_FIELD(ctrl), SDENGINE_FIELD(shift), SDENGINE_FIELD(alt))
    SDENGINE_STRUCT(PlayValueEntry, SDENGINE_FIELD(entity), SDENGINE_FIELD(component), SDENGINE_FIELD(field),
                    SDENGINE_FIELD(value))
    SDENGINE_STRUCT(AnimatorParameterEntry, SDENGINE_FIELD(name), SDENGINE_FIELD(value))
    SDENGINE_STRUCT(PlaySceneItem, SDENGINE_FIELD(handle), SDENGINE_FIELD(name), SDENGINE_FIELD(is_loaded),
                    SDENGINE_FIELD(is_active))
    SDENGINE_STRUCT(PlayEntityItem, SDENGINE_FIELD(id), SDENGINE_FIELD(parent), SDENGINE_FIELD(index),
                    SDENGINE_FIELD(scene), SDENGINE_FIELD(name), SDENGINE_FIELD(is_active), SDENGINE_FIELD(components))
    SDENGINE_STRUCT(PlayEntityAncestor, SDENGINE_FIELD(entity), SDENGINE_FIELD(components))
    SDENGINE_STRUCT(ViewGizmos, SDENGINE_FIELD(grid), SDENGINE_FIELD(icons), SDENGINE_FIELD(volume))
    SDENGINE_STRUCT(GizmoEntityState, SDENGINE_FIELD(guid), SDENGINE_FIELD(local_position),
                    SDENGINE_FIELD(local_rotation), SDENGINE_FIELD(local_scale))
    SDENGINE_STRUCT(GizmoRectState, SDENGINE_FIELD(guid), SDENGINE_FIELD(anchor_min), SDENGINE_FIELD(anchor_max),
                    SDENGINE_FIELD(anchored_position), SDENGINE_FIELD(size_delta))
    SDENGINE_STRUCT(ViewSnap, SDENGINE_FIELD(move), SDENGINE_FIELD(rotate), SDENGINE_FIELD(scale))
    SDENGINE_STRUCT(ViewResolution, SDENGINE_FIELD(width), SDENGINE_FIELD(height))
    SDENGINE_STRUCT(RenderMode, SDENGINE_FIELD(draw_mode), SDENGINE_FIELD(debug_view_mode))

    SDENGINE_MESSAGE(Hello, MessageKind::Event, SDENGINE_FIELD(protocol_hash), SDENGINE_FIELD(schema_hash),
                     SDENGINE_FIELD(build), SDENGINE_FIELD(pid), SDENGINE_FIELD(session), SDENGINE_FIELD(phase))
    SDENGINE_MESSAGE(HelloAck, MessageKind::Event)
    SDENGINE_MESSAGE(HelloReject, MessageKind::Event, SDENGINE_FIELD(code), SDENGINE_FIELD(message))
    SDENGINE_MESSAGE(InitProgress, MessageKind::Event, SDENGINE_FIELD(stage), SDENGINE_FIELD(percent))
    SDENGINE_MESSAGE(RuntimeReady, MessageKind::Event, SDENGINE_FIELD(adapter), SDENGINE_FIELD(dxr_tier),
                     SDENGINE_FIELD(debug_layer), SDENGINE_FIELD(agility_sdk))
    SDENGINE_MESSAGE(Heartbeat, MessageKind::Event, SDENGINE_FIELD(n), SDENGINE_FIELD(frame_index),
                     SDENGINE_FIELD(play_state), SDENGINE_FIELD(epoch), SDENGINE_FIELD(last_applied_seq),
                     SDENGINE_FIELD(queue_depth), SDENGINE_FIELD(busy))
    SDENGINE_MESSAGE(Bye, MessageKind::Event)
    SDENGINE_MESSAGE(Shutdown, MessageKind::Command, SDENGINE_FIELD(reason))
    SDENGINE_MESSAGE(SetTool, MessageKind::Command, SDENGINE_FIELD(tool), SDENGINE_FIELD(pivot), SDENGINE_FIELD(space))

    SDENGINE_MESSAGE(CreateEntity, MessageKind::Command, SDENGINE_FIELD(guid), SDENGINE_FIELD(parent),
                     SDENGINE_FIELD(index), SDENGINE_FIELD(components))
    SDENGINE_MESSAGE(DestroyEntity, MessageKind::Command, SDENGINE_FIELD(guid))
    SDENGINE_MESSAGE(Reparent, MessageKind::Command, SDENGINE_FIELD(guid), SDENGINE_FIELD(parent),
                     SDENGINE_FIELD(index))
    SDENGINE_MESSAGE(AddComponent, MessageKind::Command, SDENGINE_FIELD(guid), SDENGINE_FIELD(component),
                     SDENGINE_FIELD(data))
    SDENGINE_MESSAGE(RemoveComponent, MessageKind::Command, SDENGINE_FIELD(guid), SDENGINE_FIELD(component))
    SDENGINE_MESSAGE(SetFields, MessageKind::Command, SDENGINE_FIELD(guid), SDENGINE_FIELD(component),
                     SDENGINE_FIELD(fields))
    SDENGINE_MESSAGE(Batch, MessageKind::Command, SDENGINE_FIELD(commands))
    SDENGINE_MESSAGE(EditPlayEntity, MessageKind::Command, SDENGINE_FIELD(commands))
    SDENGINE_MESSAGE(SetSelection, MessageKind::Command, SDENGINE_FIELD(ids), SDENGINE_FIELD(primary))
    SDENGINE_MESSAGE(SetPlayState, MessageKind::Command, SDENGINE_FIELD(state), SDENGINE_FIELD(step_frame))
    SDENGINE_MESSAGE(SetPlayScene, MessageKind::Command, SDENGINE_FIELD(path))
    SDENGINE_MESSAGE(SetTimeScale, MessageKind::Command, SDENGINE_FIELD(time_scale))

    SDENGINE_MESSAGE(PlayStateChanged, MessageKind::Event, SDENGINE_FIELD(state), SDENGINE_FIELD(frame_index))
    SDENGINE_MESSAGE(LogBatch, MessageKind::Event, SDENGINE_FIELD(entries))
    SDENGINE_MESSAGE(Stats, MessageKind::Event, SDENGINE_FIELD(fps), SDENGINE_FIELD(cpu_ms), SDENGINE_FIELD(gpu_ms),
                     SDENGINE_FIELD(debug_layer_enabled), SDENGINE_FIELD(debug_layer_error_count),
                     SDENGINE_FIELD(debug_layer_warning_count))
    SDENGINE_MESSAGE(PlayValues, MessageKind::Event, SDENGINE_FIELD(values))
    SDENGINE_MESSAGE(PlayHierarchy, MessageKind::Event, SDENGINE_FIELD(reset), SDENGINE_FIELD(more),
                     SDENGINE_FIELD(scenes), SDENGINE_FIELD(removed), SDENGINE_FIELD(entities))
    SDENGINE_MESSAGE(PlayEntityValues, MessageKind::Event, SDENGINE_FIELD(entity), SDENGINE_FIELD(components),
                     SDENGINE_FIELD(ancestors))
    SDENGINE_MESSAGE(UiDrivenRect, MessageKind::Event, SDENGINE_FIELD(entity), SDENGINE_FIELD(anchored_position),
                     SDENGINE_FIELD(size_delta), SDENGINE_FIELD(parent_size))
    SDENGINE_MESSAGE(GizmoBegin, MessageKind::Event, SDENGINE_FIELD(session), SDENGINE_FIELD(tool),
                     SDENGINE_FIELD(space), SDENGINE_FIELD(entities), SDENGINE_FIELD(rects))
    SDENGINE_MESSAGE(GizmoUpdate, MessageKind::Event, SDENGINE_FIELD(session), SDENGINE_FIELD(entities),
                     SDENGINE_FIELD(rects))
    SDENGINE_MESSAGE(GizmoEnd, MessageKind::Event, SDENGINE_FIELD(session), SDENGINE_FIELD(entities),
                     SDENGINE_FIELD(rects))
    SDENGINE_MESSAGE(GizmoCancel, MessageKind::Event, SDENGINE_FIELD(session))

    SDENGINE_MESSAGE(PickAt, MessageKind::Query, SDENGINE_FIELD(view_id), SDENGINE_FIELD(x), SDENGINE_FIELD(y),
                     SDENGINE_FIELD(mode))
    SDENGINE_MESSAGE(PickAtResult, MessageKind::Response, SDENGINE_FIELD(hit), SDENGINE_FIELD(guid),
                     SDENGINE_FIELD(position), SDENGINE_FIELD(normal))
    SDENGINE_MESSAGE(QueryNodeTree, MessageKind::Query, SDENGINE_FIELD(guid))
    SDENGINE_MESSAGE(QueryNodeTreeResult, MessageKind::Response, SDENGINE_FIELD(found), SDENGINE_FIELD(error),
                     SDENGINE_FIELD(nodes), SDENGINE_FIELD(meshes), SDENGINE_FIELD(materials), SDENGINE_FIELD(skins))
    SDENGINE_MESSAGE(SetAudioMute, MessageKind::Command, SDENGINE_FIELD(muted))
    SDENGINE_MESSAGE(QueryAudioClip, MessageKind::Query, SDENGINE_FIELD(guid))
    SDENGINE_MESSAGE(QueryAudioClipResult, MessageKind::Response, SDENGINE_FIELD(found), SDENGINE_FIELD(error),
                     SDENGINE_FIELD(length_seconds), SDENGINE_FIELD(frequency), SDENGINE_FIELD(channel_count),
                     SDENGINE_FIELD(peaks))
    SDENGINE_MESSAGE(PlayAudioPreview, MessageKind::Command, SDENGINE_FIELD(guid), SDENGINE_FIELD(preview_id))
    SDENGINE_MESSAGE(StopAudioPreview, MessageKind::Command)
    SDENGINE_MESSAGE(ClearPlayerPrefs, MessageKind::Command)
    SDENGINE_MESSAGE(AudioPreviewEnded, MessageKind::Event, SDENGINE_FIELD(preview_id), SDENGINE_FIELD(error))
    SDENGINE_MESSAGE(SubscribeAudioMeters, MessageKind::Command, SDENGINE_FIELD(guid))
    SDENGINE_MESSAGE(AudioMeters, MessageKind::Event, SDENGINE_FIELD(guid), SDENGINE_FIELD(file_ids),
                     SDENGINE_FIELD(peaks))
    SDENGINE_MESSAGE(ControlParticlePreview, MessageKind::Command, SDENGINE_FIELD(action))
    SDENGINE_MESSAGE(SetParticlePreviewSpeed, MessageKind::Command, SDENGINE_FIELD(speed))
    SDENGINE_MESSAGE(ParticlePreviewState, MessageKind::Event, SDENGINE_FIELD(is_active), SDENGINE_FIELD(play_state),
                     SDENGINE_FIELD(time), SDENGINE_FIELD(speed))
    SDENGINE_MESSAGE(SubscribeAnimatorState, MessageKind::Command, SDENGINE_FIELD(entity))
    SDENGINE_MESSAGE(AnimatorStateChanged, MessageKind::Event, SDENGINE_FIELD(entity), SDENGINE_FIELD(controller),
                     SDENGINE_FIELD(current_state), SDENGINE_FIELD(current_progress), SDENGINE_FIELD(next_state),
                     SDENGINE_FIELD(next_progress), SDENGINE_FIELD(transition), SDENGINE_FIELD(weight),
                     SDENGINE_FIELD(parameters))
    SDENGINE_MESSAGE(SetAnimatorParameter, MessageKind::Command, SDENGINE_FIELD(entity), SDENGINE_FIELD(name),
                     SDENGINE_FIELD(value))
    SDENGINE_MESSAGE(DumpWorld, MessageKind::Query, SDENGINE_FIELD(guid))
    SDENGINE_MESSAGE(DumpWorldResult, MessageKind::Response, SDENGINE_FIELD(found), SDENGINE_FIELD(entity_count),
                     SDENGINE_FIELD(components))

    SDENGINE_MESSAGE(CaptureFrame, MessageKind::Query, SDENGINE_FIELD(view_id), SDENGINE_FIELD(path),
                     SDENGINE_FIELD(editor_overlay), SDENGINE_FIELD(settle_frames))
    SDENGINE_MESSAGE(CaptureFrameResult, MessageKind::Response, SDENGINE_FIELD(written), SDENGINE_FIELD(width),
                     SDENGINE_FIELD(height), SDENGINE_FIELD(error))

    SDENGINE_MESSAGE(CapturePix, MessageKind::Command)
    SDENGINE_MESSAGE(PixStatus, MessageKind::Event, SDENGINE_FIELD(available))
    SDENGINE_MESSAGE(PixCaptured, MessageKind::Event, SDENGINE_FIELD(ok), SDENGINE_FIELD(path), SDENGINE_FIELD(error))

    SDENGINE_MESSAGE(DebugGetPanels, MessageKind::Query)
    SDENGINE_MESSAGE(DebugGetPanelsResult, MessageKind::Response, SDENGINE_FIELD(revision), SDENGINE_FIELD(definitions))
    SDENGINE_MESSAGE(DebugPanelsChanged, MessageKind::Event, SDENGINE_FIELD(revision))
    SDENGINE_MESSAGE(DebugValues, MessageKind::Event, SDENGINE_FIELD(revision), SDENGINE_FIELD(values))
    SDENGINE_MESSAGE(DebugSubscribe, MessageKind::Command, SDENGINE_FIELD(panels), SDENGINE_FIELD(hz))
    SDENGINE_MESSAGE(DebugSetWidget, MessageKind::Command, SDENGINE_FIELD(panel), SDENGINE_FIELD(widget),
                     SDENGINE_FIELD(revision), SDENGINE_FIELD(value))
    SDENGINE_MESSAGE(DebugInvoke, MessageKind::Command, SDENGINE_FIELD(panel), SDENGINE_FIELD(widget),
                     SDENGINE_FIELD(revision))
    SDENGINE_MESSAGE(StaleRevision, MessageKind::Event, SDENGINE_FIELD(revision))
    SDENGINE_MESSAGE(RenderGraphSnapshot, MessageKind::Event, SDENGINE_FIELD(passes), SDENGINE_FIELD(resources),
                     SDENGINE_FIELD(accesses))
    SDENGINE_MESSAGE(SetRenderGraphLive, MessageKind::Command, SDENGINE_FIELD(live))

    SDENGINE_MESSAGE(ViewAttach, MessageKind::Command, SDENGINE_FIELD(view_id), SDENGINE_FIELD(parent_hwnd),
                     SDENGINE_FIELD(width), SDENGINE_FIELD(height), SDENGINE_FIELD(dpi), SDENGINE_FIELD(kind))
    SDENGINE_MESSAGE(ViewResize, MessageKind::Command, SDENGINE_FIELD(view_id), SDENGINE_FIELD(width),
                     SDENGINE_FIELD(height), SDENGINE_FIELD(dpi))
    SDENGINE_MESSAGE(ViewDetach, MessageKind::Command, SDENGINE_FIELD(view_id))
    SDENGINE_MESSAGE(ViewReady, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(width),
                     SDENGINE_FIELD(height))
    SDENGINE_MESSAGE(ViewLost, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(reason))
    SDENGINE_MESSAGE(ViewFocus, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(focused))
    SDENGINE_MESSAGE(Shortcut, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(chord))
    SDENGINE_MESSAGE(DropOnView, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(guid), SDENGINE_FIELD(x),
                     SDENGINE_FIELD(y))
    SDENGINE_MESSAGE(Picked, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(guid), SDENGINE_FIELD(ctrl),
                     SDENGINE_FIELD(shift), SDENGINE_FIELD(x), SDENGINE_FIELD(y))
    SDENGINE_MESSAGE(QueryView, MessageKind::Query, SDENGINE_FIELD(view_id))
    SDENGINE_MESSAGE(QueryViewResult, MessageKind::Response, SDENGINE_FIELD(view_id), SDENGINE_FIELD(attached),
                     SDENGINE_FIELD(width), SDENGINE_FIELD(height))
    SDENGINE_MESSAGE(InjectInput, MessageKind::Command, SDENGINE_FIELD(view_id), SDENGINE_FIELD(events))
    SDENGINE_MESSAGE(SetViewOptions, MessageKind::Command, SDENGINE_FIELD(view_id), SDENGINE_FIELD(camera_speed),
                     SDENGINE_FIELD(snap), SDENGINE_FIELD(gizmos), SDENGINE_FIELD(render_mode),
                     SDENGINE_FIELD(show_stats), SDENGINE_FIELD(aspect), SDENGINE_FIELD(resolution))
    SDENGINE_MESSAGE(GameViewState, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(main_camera_name),
                     SDENGINE_FIELD(screen_width), SDENGINE_FIELD(screen_height))
    SDENGINE_MESSAGE(DebugSetOverlay, MessageKind::Command, SDENGINE_FIELD(view_id), SDENGINE_FIELD(visible))
    SDENGINE_MESSAGE(DebugOverlayChanged, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(visible))
    SDENGINE_MESSAGE(RenderModeChanged, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(render_mode))
    SDENGINE_MESSAGE(FocusSelection, MessageKind::Command, SDENGINE_FIELD(view_id))
    SDENGINE_MESSAGE(SetViewCamera, MessageKind::Command, SDENGINE_FIELD(view_id), SDENGINE_FIELD(position),
                     SDENGINE_FIELD(rotation), SDENGINE_FIELD(speed), SDENGINE_FIELD(distance))
    SDENGINE_MESSAGE(ViewCamera, MessageKind::Event, SDENGINE_FIELD(view_id), SDENGINE_FIELD(pivot),
                     SDENGINE_FIELD(rotation), SDENGINE_FIELD(distance), SDENGINE_FIELD(speed))
    SDENGINE_MESSAGE(QueryViewCamera, MessageKind::Query, SDENGINE_FIELD(view_id))
    SDENGINE_MESSAGE(QueryViewCameraResult, MessageKind::Response, SDENGINE_FIELD(view_id), SDENGINE_FIELD(position),
                     SDENGINE_FIELD(rotation), SDENGINE_FIELD(speed), SDENGINE_FIELD(pivot), SDENGINE_FIELD(distance),
                     SDENGINE_FIELD(yaw), SDENGINE_FIELD(pitch))
    SDENGINE_MESSAGE(QueryGizmo, MessageKind::Query, SDENGINE_FIELD(view_id))
    SDENGINE_MESSAGE(QueryGizmoResult, MessageKind::Response, SDENGINE_FIELD(view_id), SDENGINE_FIELD(visible),
                     SDENGINE_FIELD(center), SDENGINE_FIELD(x_axis), SDENGINE_FIELD(y_axis), SDENGINE_FIELD(z_axis))
    SDENGINE_MESSAGE(SyncBegin, MessageKind::Command, SDENGINE_FIELD(epoch), SDENGINE_FIELD(reason),
                     SDENGINE_FIELD(entity_count))
    SDENGINE_MESSAGE(SyncDoc, MessageKind::Command, SDENGINE_FIELD(epoch), SDENGINE_FIELD(guid), SDENGINE_FIELD(kind),
                     SDENGINE_FIELD(yaml))
    SDENGINE_MESSAGE(DocPatch, MessageKind::Command, SDENGINE_FIELD(guid), SDENGINE_FIELD(path), SDENGINE_FIELD(value))
    SDENGINE_MESSAGE(DocSet, MessageKind::Command, SDENGINE_FIELD(guid), SDENGINE_FIELD(kind), SDENGINE_FIELD(body))
    SDENGINE_MESSAGE(SyncChunk, MessageKind::Command, SDENGINE_FIELD(epoch), SDENGINE_FIELD(index),
                     SDENGINE_FIELD(yaml))
    SDENGINE_MESSAGE(SyncEnd, MessageKind::Command, SDENGINE_FIELD(epoch), SDENGINE_FIELD(entity_count),
                     SDENGINE_FIELD(digest))
    SDENGINE_MESSAGE(SyncApplied, MessageKind::Event, SDENGINE_FIELD(epoch))
    SDENGINE_MESSAGE(SyncFailed, MessageKind::Event, SDENGINE_FIELD(epoch), SDENGINE_FIELD(code),
                     SDENGINE_FIELD(detail))
    SDENGINE_MESSAGE(Ack, MessageKind::Event, SDENGINE_FIELD(epoch), SDENGINE_FIELD(applied), SDENGINE_FIELD(rejected),
                     SDENGINE_FIELD(frame_index))
    SDENGINE_MESSAGE(AssetReloaded, MessageKind::Event, SDENGINE_FIELD(guid), SDENGINE_FIELD(kind))
    SDENGINE_MESSAGE(NeedResync, MessageKind::Event, SDENGINE_FIELD(epoch), SDENGINE_FIELD(reason))
    SDENGINE_MESSAGE(DigestCheck, MessageKind::Command, SDENGINE_FIELD(epoch), SDENGINE_FIELD(seq),
                     SDENGINE_FIELD(entity_count), SDENGINE_FIELD(digest))
    SDENGINE_MESSAGE(DigestResult, MessageKind::Event, SDENGINE_FIELD(epoch), SDENGINE_FIELD(seq),
                     SDENGINE_FIELD(match), SDENGINE_FIELD(entity_count), SDENGINE_FIELD(digest))

    namespace Detail
    {
        nlohmann::json WriteMessageBody(const MessageInfo& info, const void* message)
        {
            nlohmann::json body = nlohmann::json::object();
            for (const FieldInfo& field : info.fields)
            {
                body[field.name] = field.read(message);
            }
            return body;
        }

        Result<void, EnvelopeError> ReadMessageBody(const MessageInfo& info, const nlohmann::json& body, void* message)
        {
            if (!body.is_object())
            {
                return std::unexpected(EnvelopeError::BadBody);
            }
            for (const FieldInfo& field : info.fields)
            {
                const auto value = body.find(field.name);
                if (value == body.end())
                {
                    continue;
                }
                if (!field.write(message, *value))
                {
                    return std::unexpected(EnvelopeError::BadBody);
                }
            }
            return {};
        }
    }
}
