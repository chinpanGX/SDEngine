using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Animator;

/// <summary>矢印 1 本。FileId が 0 なら、Entry から既定の状態への線で、選べない。</summary>
/// <param name="Points">図の座標の折れ線。2 点なら直線、4 点なら自分への遷移。行き先の状態が無い遷移では空で、描かない。</param>
public sealed record AnimatorEdge(TransitionOwner Owner, long FileId, IReadOnlyList<GraphPosition> Points);

/// <summary>Animator の図の、箱の大きさ、矢印の点、当たり判定。値は図の座標で、拡大の倍率は呼ぶ側が掛ける。</summary>
public static class AnimatorGraphGeometry
{
    public const float StateWidth = 200;
    public const float StateHeight = 40;
    public const float FixedNodeWidth = 160;
    public const float FixedNodeHeight = 30;

    // 同じ持ち主と行き先の遷移を、重ならないように離す幅。
    private const float FirstOffset = 6;
    private const float OffsetStep = 12;
    private const float LoopHalfWidth = 20;
    private const float LoopHalfWidthStep = 8;
    private const float LoopDepth = 24;
    private const float LoopDepthStep = 12;

    /// <summary>
    /// 描く順の矢印。既定の状態への線、状態の遷移（状態の順、遷移の順）、Any State の遷移、Entry の遷移。
    /// 行き先の状態が無い遷移は、点の無い矢印で返す。図には描かないが、遷移の一覧から選んで直せるようにするため。
    /// </summary>
    public static IReadOnlyList<AnimatorEdge> CreateEdges(AnimatorControllerData data)
    {
        var centers = new Dictionary<long, GraphPosition>();
        foreach (var state in data.States)
        {
            centers[state.FileId] = Center(state.Position, StateWidth, StateHeight);
        }
        var entry = Center(data.EntryPosition, FixedNodeWidth, FixedNodeHeight);
        var anyState = Center(data.AnyStatePosition, FixedNodeWidth, FixedNodeHeight);
        var exit = Center(data.ExitPosition, FixedNodeWidth, FixedNodeHeight);
        List<AnimatorEdge> edges = [];
        // 持ち主と行き先の組が同じ遷移の中での、0 からの番号。
        var counts = new Dictionary<(TransitionOwner Owner, long? Destination), int>();

        if (centers.TryGetValue(data.DefaultState, out var defaultState))
        {
            edges.Add(new AnimatorEdge(TransitionOwner.Entry, 0, [entry, defaultState]));
        }
        foreach (var state in data.States)
        {
            foreach (var transition in state.Transitions)
            {
                Add(TransitionOwner.State(state.FileId), centers[state.FileId], transition.FileId, transition.Destination);
            }
        }
        foreach (var transition in data.AnyStateTransitions)
        {
            Add(TransitionOwner.AnyState, anyState, transition.FileId, transition.Destination);
        }
        foreach (var transition in data.EntryTransitions)
        {
            Add(TransitionOwner.Entry, entry, transition.FileId, transition.Destination);
        }
        return edges;

        void Add(TransitionOwner owner, GraphPosition from, long fileId, long? destination)
        {
            GraphPosition to;
            if (destination is not { } state)
            {
                to = exit;
            }
            else if (!centers.TryGetValue(state, out to))
            {
                edges.Add(new AnimatorEdge(owner, fileId, []));
                return;
            }
            var key = (owner, destination);
            var number = counts.GetValueOrDefault(key);
            counts[key] = number + 1;
            var isLoop = !owner.IsAnyState && !owner.IsEntry && owner.FileId == destination;
            edges.Add(new AnimatorEdge(owner, fileId, isLoop ? Loop(from, number) : Line(from, to, number)));
        }
    }

    /// <summary>
    /// 折れ線の、初めの点から全長の fraction の分だけの点。fraction は 0〜1 に切る。割合は、線分ごとではなく全長で測る。
    /// 0 と、点が 2 つ未満のときは空。
    /// </summary>
    public static IReadOnlyList<GraphPosition> TakeFraction(IReadOnlyList<GraphPosition> points, double fraction)
    {
        // NaN も、ここで空にする。
        if (points.Count < 2 || !(fraction > 0))
        {
            return [];
        }
        double total = 0;
        for (var i = 1; i < points.Count; i++)
        {
            total += Distance(points[i - 1], points[i]);
        }
        var remaining = total * Math.Min(fraction, 1);
        List<GraphPosition> taken = [points[0]];
        // 端がちょうど点に乗ったときに、長さ 0 の線分を足さないための幅。
        const double Epsilon = 1e-6;
        for (var i = 1; i < points.Count && remaining > Epsilon; i++)
        {
            var length = Distance(points[i - 1], points[i]);
            if (remaining >= length - Epsilon)
            {
                taken.Add(points[i]);
            }
            else
            {
                var t = (float)(remaining / length);
                taken.Add(new GraphPosition(
                    points[i - 1].X + ((points[i].X - points[i - 1].X) * t), points[i - 1].Y + ((points[i].Y - points[i - 1].Y) * t)));
            }
            remaining -= length;
        }
        return taken;

        static double Distance(GraphPosition from, GraphPosition to)
        {
            return Math.Sqrt(((to.X - from.X) * (double)(to.X - from.X)) + ((to.Y - from.Y) * (double)(to.Y - from.Y)));
        }
    }

    /// <summary>矢じりを置く点と、その向き（長さ 1）。点の無い矢印には使わない。直線は線の中央、自分への遷移は 2 本目の線分の中央。</summary>
    public static (GraphPosition Point, GraphPosition Direction) Arrow(AnimatorEdge edge)
    {
        var start = edge.Points.Count == 2 ? 0 : 1;
        var from = edge.Points[start];
        var to = edge.Points[start + 1];
        return (new GraphPosition((from.X + to.X) / 2, (from.Y + to.Y) / 2), Direction(from, to));
    }

    /// <summary>
    /// <paramref name="point"/> に一番近い遷移。<paramref name="tolerance"/>（図の座標）より遠ければ null。
    /// 同じ近さなら、後に描いたもの。Entry から既定の状態への線は、遷移ではないので返さない。
    /// </summary>
    public static AnimatorEdge? HitTest(IReadOnlyList<AnimatorEdge> edges, GraphPosition point, float tolerance)
    {
        AnimatorEdge? nearest = null;
        var nearestDistance = tolerance;
        foreach (var edge in edges)
        {
            if (edge.FileId == 0 || edge.Points.Count == 0)
            {
                continue;
            }
            var distance = float.MaxValue;
            for (var i = 0; i + 1 < edge.Points.Count; i++)
            {
                distance = MathF.Min(distance, DistanceToSegment(point, edge.Points[i], edge.Points[i + 1]));
            }
            if (distance <= nearestDistance)
            {
                nearest = edge;
                nearestDistance = distance;
            }
        }
        return nearest;
    }

    private static GraphPosition Center(GraphPosition position, float width, float height)
    {
        return new GraphPosition(position.X + (width / 2), position.Y + (height / 2));
    }

    // 中心が重なる 2 つの箱では、向きを決められないので、右向きとみなす。
    private static GraphPosition Direction(GraphPosition from, GraphPosition to)
    {
        var dx = to.X - from.X;
        var dy = to.Y - from.Y;
        var length = MathF.Sqrt((dx * dx) + (dy * dy));
        return length > 0 ? new GraphPosition(dx / length, dy / length) : new GraphPosition(1, 0);
    }

    // 進む向きの右へずらす。逆向きの遷移は右が反対になるので、反対の側に離れる。
    private static GraphPosition[] Line(GraphPosition from, GraphPosition to, int number)
    {
        var direction = Direction(from, to);
        var offset = FirstOffset + (OffsetStep * number);
        var x = -direction.Y * offset;
        var y = direction.X * offset;
        return [new GraphPosition(from.X + x, from.Y + y), new GraphPosition(to.X + x, to.Y + y)];
    }

    // 箱の下の辺から出て、同じ辺に戻る。
    private static GraphPosition[] Loop(GraphPosition center, int number)
    {
        var bottom = center.Y + (StateHeight / 2);
        var half = LoopHalfWidth + (LoopHalfWidthStep * number);
        var low = bottom + LoopDepth + (LoopDepthStep * number);
        return
        [
            new GraphPosition(center.X + half, bottom), new GraphPosition(center.X + half, low),
            new GraphPosition(center.X - half, low), new GraphPosition(center.X - half, bottom),
        ];
    }

    private static float DistanceToSegment(GraphPosition point, GraphPosition from, GraphPosition to)
    {
        var dx = to.X - from.X;
        var dy = to.Y - from.Y;
        var lengthSquared = (dx * dx) + (dy * dy);
        var t = lengthSquared > 0 ? Math.Clamp((((point.X - from.X) * dx) + ((point.Y - from.Y) * dy)) / lengthSquared, 0, 1) : 0;
        var x = from.X + (dx * t) - point.X;
        var y = from.Y + (dy * t) - point.Y;
        return MathF.Sqrt((x * x) + (y * y));
    }
}
