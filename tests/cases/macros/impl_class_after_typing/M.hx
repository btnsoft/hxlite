import haxe.macro.Type;
class M { static function i() haxe.macro.Context.onAfterTyping(ts -> for (t in ts) switch t { case TClassDecl(_.get() => c) if (c.module == "Main"): trace(c.name); case _: }); }
