import haxe.macro.Type;
class M { static function i() {
 haxe.macro.Context.onAfterTyping(ts -> for (t in ts) switch t { case TClassDecl(_.get() => c) if (c.module == "Main"): d(c); case _: });
 haxe.macro.Context.onGenerate(ts -> for (t in ts) switch t { case TInst(_.get() => c, _) if (c.module == "Main"): d(c); case _: });
}
static function d(c:ClassType) trace(c.pack, c.name, c.isPrivate, c.isFinal, c.params.length, c.doc, c.meta.get().map(m -> m.name), c.kind.getName(), c.constructor == null, c.statics.get().map(f -> f.name), c.pos); }
