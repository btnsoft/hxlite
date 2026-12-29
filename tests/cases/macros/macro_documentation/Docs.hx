import haxe.macro.Context;
class Docs { macro public static function d() { var out = []; for (t in Context.getModule("T")) switch t {
 case TInst(_.get() => c, _) if (!c.isPrivate): out.push(c.name + "=" + c.doc); for (f in c.fields.get().concat(c.statics.get())) out.push(f.name + "=" + f.doc);
 case TEnum(_.get() => c, _): out.push(c.name + "=" + c.doc); for (n in c.names) out.push(n + "=" + c.constructs[n].doc);
 case TType(_.get() => c, _): out.push(c.name + "=" + c.doc); switch c.type { case TAnonymous(_.get() => a): for (f in a.fields) out.push(f.name + "=" + f.doc); case _: }
 case TAbstract(_.get() => c, _): out.push(c.name + "=" + c.doc); 
 case _: } return macro $v{out}; } }
