import haxe.macro.Context; import haxe.macro.Type; import haxe.macro.Expr;
using haxe.macro.Tools;
class M { public static macro function go() { var out = [];
	function show(o:String, f:ClassField) { var e = f.expr(); out.push(o + "." + f.name + " " + f.kind + " " + (e == null ? "null" : ~/#pos\([^)]*\)|\bid => \d+|\(\d+\)/g.replace(e.toString(true), "") + " | " + e.t.toString() + " | " + Std.string(e.expr).split("(")[0])); }
	for (n in ["EA", "ES", "AB", "AF", "AT"]) switch Context.getType("T." + n) { case TAbstract(_.get() => a, _): for (f in a.impl.get().statics.get()) show(n, f); default: }
	switch Context.getType("T.CL") { case TInst(_.get() => c, _): for (f in c.statics.get().concat(c.fields.get())) show("CL", f); default: }
	return macro $v{out.join("\n")}; } }
