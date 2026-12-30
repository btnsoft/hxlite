package haxe.macro;

import haxe.display.Display;
import haxe.macro.Expr;
import haxe.macro.PlatformConfig;

/* Compiler configuration as visible from macros. */
class Compiler {
	macro static public function getDefine(key:String) {
		var v = haxe.macro.Context.definedValue(key);
		return macro $v{v};
	}
	#if macro
	static function setDefine(flag:String, value:Null<String>):Void;
	public static function define(flag:String, ?value:String):Void {
		Context.assertInitMacro();
		setDefine(flag, value);
	}

	static function globalMetadata(path:String, meta:String, recursive:Bool, toTypes:Bool, toFields:Int):Void;
	public static function addGlobalMetadata(pathFilter:String, meta:String, recursive:Bool = true, toTypes:Bool = true, toFields:Bool = false):Void
		globalMetadata(pathFilter, meta, recursive, toTypes, toFields ? 3 : 0);
	@:deprecated
	public static function addMetadata(meta:String, className:String, ?field:String, ?isStatic:Bool):Void
		if (field == null) globalMetadata(className, meta, false, true, 0) else globalMetadata(className + "." + field, meta, false, false, isStatic ? 1 : 2);
	public static function nullSafety(path:String, mode:haxe.macro.Compiler.NullSafetyMode = Loose, recursive:Bool = true):Void
		addGlobalMetadata(path, "@:nullSafety(" + mode + ")", recursive);
	/* Everything reachable is kept anyway; the metadata stays visible. */
	public static function keep(?path:String, ?paths:Array<String>, recursive:Bool = true):Void {
		if (path != null) addGlobalMetadata(path, "@:keep", recursive, true, true);
		if (paths != null) for (p in paths) addGlobalMetadata(p, "@:keep", recursive, true, true);
	}
	/* What macros have set. No program is written there. */
	static var output = "";
	public static function getOutput():String return output;
	public static function setOutput(fileOrDir:String):Void output = given(fileOrDir);
	public static function getDisplayPos():Null<{file:String, pos:Int}> return null;
	public static function addNativeLib(name:String):Void {
		Context.assertInitMacro();
		var target = Context.defined("cross") ? "cross" : "eval";
		throw "Target " + target + " does not support native libraries (trying to load " + given(name) + ")";
	}
	public static function addNativeArg(argument:String):Void {
		given(argument);
		throw "Unsupported platform";
	}
	static function addFolder(path:String):Void;
	public static function addClassPath(path:String):Void {
		Context.assertInitMacro();
		addFolder(path);
	}
	public static function setCustomJSGenerator(callb:JSGenApi->Void):Void {}
	/* Descriptions are for the help of the reference compiler. Here they are only checked. */
	public static function registerMetadataDescriptionFile(path:String, ?source:String):Void
		for (meta in readDescriptions(path)) registerCustomMetadata(meta, source);
	public static function registerDefinesDescriptionFile(path:String, ?source:String):Void
		for (define in readDescriptions(path)) registerCustomDefine(define, source);
	public static function registerCustomMetadata(meta:MetadataDescription, ?source:String):Void {
		checkPlatforms(given(meta).platforms);
		if (meta.targets != null) for (target in meta.targets) switch given(target) {
			case Class | ClassField | Abstract | AbstractField | Enum | Typedef | AnyField | Expr | TypeParameter:
			case _: throw "invalid metadata target " + target;
		}
		given(meta.metadata);
		given(meta.doc);
	}
	public static function registerCustomDefine(define:DefineDescription, ?source:String):Void {
		checkPlatforms(given(define).platforms);
		given(define.define);
		given(define.doc);
	}
	static function checkPlatforms(platforms:Null<Array<Platform>>):Void
		if (platforms != null) for (platform in platforms) switch given(platform) {
			case Cross | Js | Lua | Neko | Flash | Php | Cpp | Cs | Java | Python | Hl | Eval:
			case _: throw "invalid platform " + platform;
		}
	static function readDescriptions<T>(path:String):Array<T> {
		var content:Dynamic = given(haxe.Json.parse(sys.io.File.getContent(path)));
		if (!(content is Array)) throw "Unexpected value " + content + ", expected Array";
		return content;
	}
	static function given<T>(value:Null<T>):T {
		if (value == null) throw "Null Access";
		return value;
	}

	static function arguments():Array<String>;
	static function entryPoint():Null<String>;
	static function libraryPath():Null<String>;
	public static function getConfiguration():Null<CompilerConfiguration> {
		var name = entryPoint(), args = arguments(), library = libraryPath(), cross = Context.defined("cross");
		var others = ["cpp", "cs", "flash", "hl", "java", "js", "jvm", "lua", "neko", "php", "python"];
		if (cross)
			others.push("eval");
		var main = name == null ? null : name.split("."), any = {pack: ["StdTypes"], name: "Dynamic"};
		return {
			version: Std.int(Std.parseFloat(Context.definedValue("haxe_ver")) * 1000 + 0.5),
			args: args,
			debug: Context.defined("debug"),
			verbose: false,
			foptimize: args.indexOf("--no-opt") == -1,
			platform: cross ? Cross : Eval,
			platformConfig: {
				staticTypeSystem: cross, sys: true, capturePolicy: cross ? None : WrapRef, padNulls: !cross, addFinalReturn: false, overloadFunctions: false,
				canSkipNonNullableArgument: true, reservedTypePaths: [], supportsFunctionEquality: true, usesUtf16: cross, thisBeforeSuper: true,
				supportsThreads: !cross, supportsUnicode: true, supportsRestArgs: false,
				exceptions: {nativeThrows: [], nativeCatches: [], avoidWrapping: true, wildcardCatch: any, baseThrow: any},
				scoping: {scope: BlockScope, flags: []}, supportsAtomics: false
			},
			stdPath: library == null ? [] : [library],
			mainClass: main == null ? null : {name: main.pop(), pack: main},
			packageRules: [for (p in others) p => Forbidden]
		};
	}

	/* Changes to declarations that are not loaded yet. */
	static final path = ~/^[A-Za-z0-9_.]+$/;
	static final ident = ~/^[A-Za-z_][A-Za-z0-9_]*$/;
	static function patchField(className:String, field:String, isStatic:Bool, type:Null<String>):Void;
	static function patch(className:String, field:String, isStatic:Bool, type:Null<String>):Void {
		if (!path.match(className) || className.charCodeAt(0) < "A".code) throw "Invalid " + className;
		if (!ident.match(type != null && field.charAt(0) == "$" ? field.substr(1) : field)) throw "Invalid " + field;
		patchField(className, field, isStatic, type);
	}
	@:deprecated("Will be removed in Haxe 5.0")
	public static function removeField(className:String, field:String, ?isStatic:Bool):Void patch(className, field, isStatic == true, null);
	@:deprecated("Will be removed in Haxe 5.0")
	public static function setFieldType(className:String, field:String, type:String, ?isStatic:Bool):Void patch(className, field, isStatic == true, type);

	/* A file of such changes, one on a line. */
	@:deprecated("Will be removed in Haxe 5.0")
	public static function patchTypes(file:String):Void {
		function target(text:String, act:(owner:String, field:String, isStatic:Bool) -> Void) {
			var isStatic = StringTools.startsWith(text, "static ");
			if (isStatic) text = text.substr(7);
			var dot = text.lastIndexOf(".");
			act(dot < 0 ? "" : text.substr(0, dot), text.substr(dot + 1), isStatic);
		}
		for (raw in sys.io.File.getContent(Context.resolvePath(file)).split("\n")) {
			var line = StringTools.trim(raw);
			if (line == "" || StringTools.startsWith(line, "//")) continue;
			if (StringTools.endsWith(line, ";")) line = line.substr(0, line.length - 1);
			var colon = line.indexOf(" : ");
			if (line.charAt(0) == "-") target(line.substr(1), (o, f, s) -> removeField(o, f, s));
			else if (line.charAt(0) == "@") {
				var words = line.split(" "), what = words.pop();
				var isStatic = words[words.length - 1] == "static";
				if (isStatic) words.pop();
				var parts = what.split("."), owner = parts.length > 1 ? parts[parts.length - 2] : "a";
				var field = owner.charAt(0) >= "a" ? null : parts.pop();
				addMetadata(words.join(" "), parts.join("."), field, isStatic);
			} else if (StringTools.startsWith(line, "enum ")) define("enumAbstract:" + line.substr(5));
			else if (colon >= 0) target(line.substr(0, colon), (o, f, s) -> setFieldType(o, f, line.substr(colon + 3), s));
			else throw "Invalid type patch " + line;
		}
	}

	/* Types that are left out of the program. */
	static function leaveOut(which:(name:String, pack:String) -> Bool):Void
		Context.onGenerate(types -> for (t in types) {
			var name = "", b:haxe.macro.Type.BaseType = switch t {
				case TInst(c, _): name = c.toString(); c.get();
				case TEnum(e, _): name = e.toString(); e.get();
				case _: null;
			}
			if (b != null && !b.isExtern && which(name, b.pack.join("."))) {
				if (!b.meta.has(":nativeGen")) b.meta.add(":hxGen", [], b.pos);
				b.exclude();
			}
		}, false);
	public static function exclude(pack:String, ?rec:Bool = true):Void
		leaveOut((name, p) -> p == pack || name == pack || rec && StringTools.startsWith(p, pack + "."));
	public static function excludeFile(fileName:String):Void {
		var names = [for (l in sys.io.File.getContent(Context.resolvePath(fileName)).split("\n")) StringTools.trim(l)];
		leaveOut((name, _) -> names.contains(name));
	}
	public static function include(pack:String, ?rec:Bool = true, ?ignore:Array<String>, ?classPaths:Array<String>, strict:Bool = false):Void {
		Context.assertInitMacro();
		Context.onAfterInitMacros(() -> {
			if (classPaths == null && Context.definedValue("display") != null && Context.definedValue("display") != "usage") return;
			if (includeFrom(pack, rec, ignore, classPaths)) return;
			if (classPaths == null && !listsFolders())
				Context.error('UNSUPPORTED: Compiler.include cannot list the package "$pack": the host hands out the sources of this program one by one', Context.currentPos());
			if (strict) Context.error('Package "$pack" was not found in any of class paths', Context.currentPos());
		});
	}
	/* The modules of the built-in library in this package, then its packages with a dot at the end. */
	static function builtIn(pack:String):Array<String>;
	/* Whether the program is read from folders. */
	static function listsFolders():Bool;
	static function includeFrom(pack:String, rec:Bool, ignore:Null<Array<String>>, classPaths:Null<Array<String>>):Bool {
		var prefix = pack == "" ? "" : pack + ".", found = false;
		function skip(name:String):Bool {
			if (ignore != null) for (rule in ignore)
				if (StringTools.endsWith(rule, "*") ? StringTools.startsWith(name, rule.substr(0, rule.length - 1)) : rule == name) return true;
			return false;
		}
		for (root in (classPaths != null ? classPaths : listsFolders() ? Context.getClassPath() : [])) {
			if (classPaths == null) {
				root = StringTools.replace(root, "\\", "/");
				if (StringTools.endsWith(root, "/")) root = root.substr(0, -1);
				if (root == "") root = ".";
			}
			var folder = pack == "" ? root : root + "/" + pack.split(".").join("/");
			if (!sys.FileSystem.exists(folder) || !sys.FileSystem.isDirectory(folder)) continue;
			found = true;
			for (file in sys.FileSystem.readDirectory(folder)) {
				var name = file.substr(0, file.length - 3);
				if (StringTools.endsWith(file, ".hx") && name.indexOf(".") < 0) {
					if (file != "import.hx" && !skip(prefix + name)) Context.getModule(prefix + name);
				} else if (rec && sys.FileSystem.isDirectory(folder + "/" + file) && !skip(prefix + file))
					includeFrom(prefix + file, true, ignore, classPaths);
			}
		}
		if (classPaths == null) for (name in builtIn(pack)) {
			found = true;
			var inner = StringTools.endsWith(name, ".");
			if (inner) name = name.substr(0, name.length - 1);
			if (skip(prefix + name)) continue;
			if (!inner) Context.getModule(prefix + name);
			else if (rec) includeFrom(prefix + name, true, ignore, null);
		}
		return found;
	}
	/* Only the JavaScript and Lua output have a place for foreign text. */
	public static function includeFile(file:String, position:IncludePosition = Top):Expr
		return switch (position : String).toLowerCase() {
			case "top" | "closure": macro {};
			case "inline": throw "UNSUPPORTED: Compiler.includeFile in inline mode is for JavaScript and Lua";
			case _: Context.error("unknown includeFile position: " + position, Context.currentPos());
		}
	public static function allowPackage(v:String):Void {}
	public static function flushDiskCache():Void;
	#end
}

enum abstract NullSafetyMode(String) to String {
	var Off;
	var Loose;
	var Strict;
	var StrictThreaded;
}

enum abstract IncludePosition(String) from String to String {
	var Top = "top";
	var Closure = "closure";
	var Inline = "inline";
}

typedef MetadataDescription = {
	final metadata:String;
	final doc:String;
	@:optional final links:Array<String>;
	@:optional final params:Array<String>;
	@:optional final platforms:Array<Platform>;
	@:optional final targets:Array<MetadataTarget>;
}

typedef DefineDescription = {
	final define:String;
	final doc:String;
	@:optional final links:Array<String>;
	@:optional final params:Array<String>;
	@:optional final platforms:Array<Platform>;
}

/* How the running build was started. */
typedef CompilerConfiguration = {
	final version:Int;
	final args:Array<String>;
	final debug:Bool;
	final verbose:Bool;
	final foptimize:Bool;
	final platform:Platform;
	final platformConfig:PlatformConfig;
	final stdPath:Array<String>;
	final mainClass:TypePath;
	final packageRules:Map<String, PackageRule>;
}

enum PackageRule {
	Forbidden;
	Directory(path:String);
	Remap(path:String);
}
