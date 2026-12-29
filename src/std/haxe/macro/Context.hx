package haxe.macro;

import haxe.macro.Expr;
import haxe.macro.Type;

enum Message { Info(msg:String, pos:Position); Warning(msg:String, pos:Position); }

/* Services of the running compiler. */
class Context {
	public static function error(msg:String, pos:Position, ?depth:Int = 0):Dynamic;
	public static function fatalError(msg:String, pos:Position, ?depth:Int = 0):Dynamic return error(msg, pos);
	public static function reportError(msg:String, pos:Position, ?depth:Int = 0):Void;
	public static function warning(msg:String, pos:Position, ?depth:Int = 0):Void;
	public static function info(msg:String, pos:Position, ?depth:Int = 0):Void;
	public static function currentPos():Position;
	public static function getExpectedType():Null<Type>;
	public static function getCallArguments():Null<Array<Expr>>;
	public static function getLocalType():Null<Type>;
	public static function getLocalModule():String;
	public static function getLocalMethod():Null<String>;
	@:deprecated("Use Context.getLocalTVars() instead")
	public static function getLocalVars():Map<String, Type>;
	public static function getBuildFields():Array<Field>;
	#if macro
	public static function defined(s:String):Bool;
	public static function definedValue(key:String):String;
	public static function getDefines():Map<String, String>;
	#else
	/* A running program knows the flags it was compiled with. */
	static function flags():Array<String>;
	public static function getDefines():Map<String, String> {
		var f = flags(), i = 0, r = new Map();
		while (i < f.length) {
			r[f[i]] = f[i + 1];
			i += 2;
		}
		return r;
	}
	public static function defined(s:String):Bool return getDefines().exists(s);
	public static function definedValue(key:String):String return getDefines()[key];
	#end
	public static function getType(name:String):Type;
	public static function getModule(name:String):Array<Type>;
	public static function parse(expr:String, pos:Position):Expr;
	public static function parseInlineString(expr:String, pos:Position):Expr;
	public static function makeExpr(v:Dynamic, pos:Position):Expr return Reify.value(v, pos);
	public static function typeof(e:Expr):Type;
	public static function typeExpr(e:Expr):TypedExpr;
	static function rawTyped(t:TypedExpr):Null<Expr>;
	static function storedVar(v:TVar, declared:Bool, pos:Position):Null<Expr>;
	static function takesThis(field:Ref<ClassField>):Bool;
	static function declaresFinal(t:TypedExpr):Bool;
	public static function storeTypedExpr(t:TypedExpr):Expr {
		var raw = rawTyped(t);
		return raw != null ? raw : #if macro TypedExprTools.toExpr(t, true) #else null #end;
	}
	public static function getTypedExpr(t:TypedExpr):Expr {
		if (t == null) throw "Invalid expression";
		return #if macro TypedExprTools.toExpr(t) #else null #end;
	}
	public static function typeAndStoreExpr(e:Expr):{final type:Ref<Type>; final expr:Expr;} {
		var t = typeExpr(e), ty = t.t;
		return {type: {get: () -> ty, toString: () -> #if macro TypeTools.toString(ty) #else "" #end}, expr: storeTypedExpr(t)};
	}
	public static function getLocalImports():Array<ImportExpr>;
	public static function getLocalUsing():Array<Ref<ClassType>>;
	static function beginImports(imports:Array<String>, usings:Array<String>):Dynamic;
	static function endImports(mark:Dynamic):Void;
	public static function withImports<X>(imports:Array<String>, usings:Array<String>, code:() -> X):X {
		var mark = beginImports(imports, usings);
		var r;
		try r = code() catch (e:Dynamic) {
			endImports(mark);
			throw e;
		}
		endImports(mark);
		return r;
	}
	public static function timer(id:String):() -> Void return () -> {};
	public static function resolveType(t:ComplexType, p:Position):Type;
	public static function toComplexType(t:Type):Null<ComplexType>;
	public static function unify(t1:Type, t2:Type):Bool;
	public static function follow(t:Type, ?once:Bool):Type;
	public static function followWithAbstracts(t:Type, once:Bool = false):Type;
	public static function getPosInfos(p:Position):{min:Int, max:Int, file:String};
	public static function makePosition(inf:{min:Int, max:Int, file:String}):Position;
	public static function defineType(t:TypeDefinition, ?moduleDependency:String):Void;
	public static function defineModule(modulePath:String, types:Array<TypeDefinition>, ?imports:Array<ImportExpr>, ?usings:Array<TypePath>):Void;
	public static function makeMonomorph():Type;
	public static function storeExpr(e:Expr):Expr;
	public static function registerModuleDependency(modulePath:String, externFile:String):Void {}
	/* Hooks run at fixed points of the compilation. */
	static var typed:Array<Array<ModuleType>->Void> = [];
	static var generating:Array<Array<Type>->Void> = [];
	static var generated:Array<Void->Void> = [];
	static var missing:Array<String->TypeDefinition> = [];
	static function hooked(kind:Int):Void;
	static var nullSafety:Array<Array<{msg:String, pos:Position}>->Void> = [];
	static function fireNullSafety(errors:Array<{msg:String, pos:Position}>):Void for (f in nullSafety) f(errors);
	/* Services of the compiler that have no function of their own. */
	static function load(f:String, nargs:Int):Dynamic
		return switch f {
			case "on_null_safety_report":
				function(callback:Array<{msg:String, pos:Position}>->Void) {
					hooked(5);
					nullSafety.push(callback);
				}
			case _: throw "Could not find function " + f;
		}
	public static function onAfterTyping(callback:Array<ModuleType>->Void):Void {
		hooked(0);
		typed.unshift(callback);
	}
	public static function onGenerate(callback:Array<Type>->Void, persistent:Bool = true):Void {
		hooked(1);
		generating.push(callback);
	}
	public static function onAfterGenerate(callback:Void->Void):Void {
		hooked(2);
		generated.push(callback);
	}
	public static function onTypeNotFound(callback:String->TypeDefinition):Void {
		hooked(3);
		missing.push(callback);
	}
	static var afterInit:Array<Void->Void> = [];
	/* A callback may register others for the same event, they run in the next round. */
	static function drain<F>(list:() -> Array<F>, call:F->Void) {
		var todo = list();
		while (todo.length > 0) {
			for (f in todo) call(f);
			todo = list();
		}
	}
	static function fireTyped(list:Array<ModuleType>):Void for (f in typed) f(list);
	static function fireGenerating(list:Array<Type>):Void
		drain(() -> { var l = generating; generating = []; l; }, f -> f(list));
	static function fireGenerated():Void
		drain(() -> { var l = generated; generated = []; l; }, f -> f());
	static function fireInit():Void
		drain(() -> { var l = afterInit; afterInit = []; l; }, f -> f());
	public static function onAfterInitMacros(callback:Void->Void):Void {
		if (initMacrosDone()) {
			callback();
			return;
		}
		hooked(4);
		afterInit.push(callback);
	}
	public static function getMainExpr():Null<TypedExpr>;
	static function fireMissing(name:String):Null<TypeDefinition> {
		for (f in missing) {
			var d = f(name);
			if (d != null) return d;
		}
		return null;
	}

	/* Equal structure gives an equal signature. */
	static function describe(v:Dynamic):String;
	public static function signature(v:Dynamic):String return haxe.crypto.Md5.encode(describe(v));

	static function addData(name:String, data:haxe.io.RawBytes):Void;
	public static function addResource(name:String, data:haxe.io.Bytes):Void addData(name, data.raw());
	static function resourceNames():Array<String>;
	static function resource(name:String):haxe.io.RawBytes;
	public static function getResources():Map<String, haxe.io.Bytes> return [for (n in resourceNames()) n => haxe.io.Bytes.ofRaw(resource(n))];
	public static function resolvePath(file:String):String;
	public static function getClassPath():Array<String>;
	public static function getAllModuleTypes():Array<ModuleType>;
	public static function getMessages():Array<Message>;
	public static function getMacroStack():Array<Position>;
	public static function getLocalTVars():Map<String, TVar>;

	public static function initMacrosDone():Bool;
	@:allow(haxe.macro.Compiler)
	static function assertInitMacro():Void
		if (initMacrosDone()) {
			var stack = getMacroStack();
			warning("This API should only be used from initialization macros.", stack.length > 2 ? stack[2] : currentPos());
		}
	public static function containsDisplayPosition(pos:Position):Bool return false;

	public static function getLocalClass():Null<Ref<ClassType>> {
		var l = getLocalType();
		if (l == null) return null;
		return switch l {
			case TInst(c, _): c;
			case _: null;
		}
	}
	public static function getDisplayMode():DisplayMode return None;
	public static function withOptions<X>(options:{?allowInlining:Bool, ?allowTransform:Bool}, code:() -> X):X return code();
	static function keepMessages(which:Array<Bool>):Void;
	public static function filterMessages(predicate:Message->Bool):Void
		keepMessages([for (m in getMessages()) predicate(m)]);
	@:deprecated
	public static function registerModuleReuseCall(modulePath:String, macroCall:String):Void
		throw "This method is no longer supported. See https://github.com/HaxeFoundation/haxe/issues/5746";
	@:deprecated
	public static function onMacroContextReused(callb:Void->Bool):Void
		throw "This method is no longer supported. See https://github.com/HaxeFoundation/haxe/issues/5746";
}
