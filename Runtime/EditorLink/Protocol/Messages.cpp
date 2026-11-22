#include "pch.h"
#include "EditorLink/Protocol/Messages.h"

#include "Core/Reflection/Reflect.h"

namespace SDEngine::EditorLink
{
    SDENGINE_ENUM(HelloRejectCode, ProtocolMismatch, SchemaMismatch, BadSession)

    SDENGINE_ENUM(GizmoTool, Hand, Move, Rotate, Scale)
    SDENGINE_ENUM(GizmoPivot, Pivot, Center)
    SDENGINE_ENUM(GizmoSpace, Global, Local)

    SDENGINE_MESSAGE(Hello, MessageKind::Event, SDENGINE_FIELD(protocol_hash), SDENGINE_FIELD(schema_hash),
                     SDENGINE_FIELD(build), SDENGINE_FIELD(pid), SDENGINE_FIELD(session), SDENGINE_FIELD(phase))
    SDENGINE_MESSAGE(HelloAck, MessageKind::Event)
    SDENGINE_MESSAGE(HelloReject, MessageKind::Event, SDENGINE_FIELD(code), SDENGINE_FIELD(message))
    SDENGINE_MESSAGE(Heartbeat, MessageKind::Event, SDENGINE_FIELD(n), SDENGINE_FIELD(frame_index),
                     SDENGINE_FIELD(play_state), SDENGINE_FIELD(epoch), SDENGINE_FIELD(last_applied_seq),
                     SDENGINE_FIELD(queue_depth), SDENGINE_FIELD(busy))
    SDENGINE_MESSAGE(Bye, MessageKind::Event)
    SDENGINE_MESSAGE(Shutdown, MessageKind::Command, SDENGINE_FIELD(reason))
    SDENGINE_MESSAGE(SetTool, MessageKind::Command, SDENGINE_FIELD(tool), SDENGINE_FIELD(pivot), SDENGINE_FIELD(space))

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
