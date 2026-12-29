package haxe.rtti;

typedef Path = String;
typedef Platforms = Array<String>;
typedef TypeParams = Array<String>;
typedef MetaData = Array<{name:String, params:Array<String>}>;
typedef FunctionArgument = {name:String, opt:Bool, t:CType, ?value:String};
typedef PathParams = {path:Path, params:Array<CType>};

/* A type as written in the description of a class. */
enum CType {
	CUnknown;
	CEnum(name:Path, params:Array<CType>);
	CClass(name:Path, params:Array<CType>);
	CTypedef(name:Path, params:Array<CType>);
	CFunction(args:Array<FunctionArgument>, ret:CType);
	CAnonymous(fields:Array<ClassField>);
	CDynamic(?t:CType);
	CAbstract(name:Path, params:Array<CType>);
}

/* How a field may be read or written. */
enum Rights {
	RNormal;
	RNo;
	RCall(m:String);
	RMethod;
	RDynamic;
	RInline;
}

typedef ClassField = {
	var name:String;
	var type:CType;
	var isPublic:Bool;
	var isFinal:Bool;
	var isOverride:Bool;
	var doc:Null<String>;
	var get:Rights;
	var set:Rights;
	var params:TypeParams;
	var platforms:Platforms;
	var meta:MetaData;
	var line:Null<Int>;
	var overloads:Null<Array<ClassField>>;
	var expr:Null<String>;
}

typedef TypeInfos = {
	var path:Path;
	var module:Path;
	var file:Null<String>;
	var params:TypeParams;
	var doc:Null<String>;
	var isPrivate:Bool;
	var platforms:Platforms;
	var meta:MetaData;
}

typedef Classdef = TypeInfos & {
	var isExtern:Bool;
	var isFinal:Bool;
	var isInterface:Bool;
	var superClass:Null<PathParams>;
	var interfaces:Array<PathParams>;
	var fields:Array<ClassField>;
	var statics:Array<ClassField>;
	var tdynamic:Null<CType>;
}

typedef EnumField = {
	var name:String;
	var args:Null<Array<{name:String, opt:Bool, t:CType}>>;
	var doc:String;
	var platforms:Platforms;
	var meta:MetaData;
}

typedef Enumdef = TypeInfos & {
	var isExtern:Bool;
	var constructors:Array<EnumField>;
}

typedef Typedef = TypeInfos & {
	var type:CType;
	var types:Map<String, CType>;
}

typedef Abstractdef = TypeInfos & {
	var to:Array<{t:CType, field:Null<String>}>;
	var from:Array<{t:CType, field:Null<String>}>;
	var impl:Classdef;
	var athis:CType;
}

enum TypeTree {
	TPackage(name:String, full:String, subs:Array<TypeTree>);
	TClassdecl(c:Classdef);
	TEnumdecl(e:Enumdef);
	TTypedecl(t:Typedef);
	TAbstractdecl(a:Abstractdef);
}

typedef TypeRoot = Array<TypeTree>;

/* Structural comparison of descriptions. */
class TypeApi {
	public static function typeInfos(t:TypeTree):TypeInfos
		return switch t {
			case TClassdecl(c): c;
			case TEnumdecl(e): e;
			case TTypedecl(d): d;
			case TAbstractdecl(a): a;
			case TPackage(_): throw "Unexpected Package";
		}

	public static function isVar(t:CType) return !t.match(CFunction(_, _));

	static function leq<T>(f:T->T->Bool, l1:Array<T>, l2:Array<T>) {
		if (l1.length != l2.length) return false;
		for (i in 0...l1.length) if (!f(l1[i], l2[i])) return false;
		return true;
	}

	public static function rightsEq(r1:Rights, r2:Rights)
		return r1 == r2 || switch [r1, r2] {
			case [RCall(a), RCall(b)]: a == b;
			case _: false;
		}

	static function argEq(a:{name:String, opt:Bool, t:CType}, b:{name:String, opt:Bool, t:CType})
		return a.name == b.name && a.opt == b.opt && typeEq(a.t, b.t);

	public static function typeEq(t1:CType, t2:CType):Bool
		return switch [t1, t2] {
			case [CUnknown, CUnknown]: true;
			case [CEnum(a, p), CEnum(b, q)] | [CClass(a, p), CClass(b, q)] | [CTypedef(a, p), CTypedef(b, q)] | [CAbstract(a, p), CAbstract(b, q)]:
				a == b && leq(typeEq, p, q);
			case [CFunction(a, r), CFunction(b, s)]: leq(argEq, a, b) && typeEq(r, s);
			case [CAnonymous(a), CAnonymous(b)]: leq(fieldEq, a, b);
			case [CDynamic(a), CDynamic(b)]: a == null || b == null ? a == b : typeEq(a, b);
			case _: false;
		}

	public static function fieldEq(f1:ClassField, f2:ClassField):Bool {
		if (f1.name != f2.name || f1.isPublic != f2.isPublic || f1.doc != f2.doc) return false;
		if (!typeEq(f1.type, f2.type) || !rightsEq(f1.get, f2.get) || !rightsEq(f1.set, f2.set)) return false;
		if (f1.params == null || f2.params == null) return f1.params == f2.params;
		return f1.params.join(":") == f2.params.join(":");
	}

	public static function constructorEq(c1:EnumField, c2:EnumField) {
		if (c1.name != c2.name || c1.doc != c2.doc) return false;
		if (c1.args == null || c2.args == null) return c1.args == c2.args;
		return leq(argEq, c1.args, c2.args);
	}
}

class CTypeTools {
	public static function toString(t:CType):String
		return switch t {
			case CUnknown: "unknown";
			case CClass(n, p) | CEnum(n, p) | CTypedef(n, p) | CAbstract(n, p):
				p.length == 0 ? n : n + "<" + p.map(toString).join(", ") + ">";
			case CFunction(args, ret):
				var from = args.length == 0 ? "Void" : args.map(argument).join(" -> ");
				from + " -> " + toString(ret);
			case CDynamic(null): "Dynamic";
			case CDynamic(d): "Dynamic<" + toString(d) + ">";
			case CAnonymous(fields): "{ " + fields.map(f -> f.name + ":" + toString(f.type)).join(", ") + "}";
		}

	static function argument(a:FunctionArgument) {
		var s = a.name == "" ? toString(a.t) : a.name + ":" + toString(a.t);
		if (a.opt) s = "?" + s;
		return a.value == null ? s : s + " = " + a.value;
	}
}
