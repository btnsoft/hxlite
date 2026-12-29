package haxe.macro;

import haxe.macro.Expr;
import haxe.macro.Type;

class TypeTools {
	static public function toComplexType(t:Null<Type>):Null<ComplexType> return t == null ? null : Context.toComplexType(t);
	#if macro
	static public function toString(t:Type):String;
	static public function toModuleType(t:Type):ModuleType;
	static public function setVarName(t:TVar, name:String):Void;
	/* the declaration used with its own parameters */
	static public function fromModuleType(mt:ModuleType):Type {
		function own(b:BaseType):Array<Type> return [for (p in b.params) p.t];
		return switch mt {
			case TClassDecl(c): TInst(c, own(c.get()));
			case TEnumDecl(e): TEnum(e, own(e.get()));
			case TTypeDecl(t): TType(t, own(t.get()));
			case TAbstract(a): Type.TAbstract(a, own(a.get()));
		}
	}
	static public function applyTypeParameters(t:Type, typeParameters:Array<TypeParameter>, concreteTypes:Array<Type>):Type;
	static public inline function follow(t:Type, ?once:Bool):Type return Context.follow(t, once);
	static public inline function followWithAbstracts(t:Type, once:Bool = false):Type return Context.followWithAbstracts(t, once);
	static public inline function unify(a:Type, b:Type):Bool return Context.unify(a, b);

	static public function getClass(t:Type):ClassType
		return switch follow(t, false) {
			case TInst(c, _): c.get();
			case _: throw "Class instance expected";
		}

	static public function getEnum(t:Type):EnumType
		return switch follow(t, false) {
			case TEnum(e, _): e.get();
			case _: throw "Enum instance expected";
		}

	static public function map(t:Type, f:Type->Type):Type
		return switch t {
			case TMono(m): m.get() == null ? t : f(m.get());
			case TEnum(_, []) | TInst(_, []) | TType(_, []) | TAbstract(_, []): t;
			case TEnum(e, l): TEnum(e, [for (x in l) f(x)]);
			case TInst(c, l): TInst(c, [for (x in l) f(x)]);
			case TType(d, l): TType(d, [for (x in l) f(x)]);
			case TAbstract(a, l): TAbstract(a, [for (x in l) f(x)]);
			case TFun(args, r): TFun([for (a in args) {name: a.name, opt: a.opt, t: f(a.t)}], f(r));
			case TDynamic(d): d == null ? t : TDynamic(f(d));
			case TLazy(g): f(g());
			case TAnonymous(a):
				var an = a.get(), changed = false;
				var fields = [for (cf in an.fields) {
					var ft = f(cf.type);
					if (ft == cf.type) cf; else {
						changed = true;
						var n = Reflect.copy(cf);
						n.type = ft;
						n;
					}
				}];
				if (!changed) t; else {
					var next:AnonType = {status: an.status, fields: fields};
					TAnonymous({get: () -> next, toString: a.toString});
				}
		}

	static function toTypePath(b:BaseType, args:Array<Type>):TypePath {
		var file = b.module.substring(b.module.lastIndexOf(".") + 1);
		return {pack: b.pack, name: file, sub: b.name, params: [for (a in args) TPType(toComplexType(a))]};
	}

	static public function iter(t:Type, f:Type->Void):Void map(t, x -> { f(x); x; });
	#end

	static public function findField(c:ClassType, name:String, isStatic:Bool = false):Null<ClassField> {
		for (f in (isStatic ? c.statics : c.fields).get()) if (f.name == name) return f;
		return c.superClass == null ? null : findField(c.superClass.t.get(), name, isStatic);
	}
}
