struct Vertex
{
    float4 position;
    float4 color;
};

cbuffer Triangle : register(b0)
{
    Vertex vertices[3];
};

struct Interpolants
{
    float4 position : SV_Position;
    float4 color : COLOR0;
};

Interpolants VSMain(uint id : SV_VertexID)
{
    Interpolants output;
    output.position = vertices[id].position;
    output.color = vertices[id].color;
    return output;
}

float4 PSMain(Interpolants input) : SV_Target
{
    return input.color;
}
