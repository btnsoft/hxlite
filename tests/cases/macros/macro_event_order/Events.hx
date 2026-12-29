#if macro
import haxe.macro.Context;
#end

class Events {
	#if macro
	static var seen:Array<String> = [];
	static var added = false;

	static function register(n:Int) {
		Context.onAfterInitMacros(() -> seen.push("init" + n));
		Context.onAfterTyping(_ -> {
			seen.push("typed" + n);
			if (added) return;
			added = true;
			var type = macro class Added {};
			Context.defineType(type);
		});
		Context.onGenerate(_ -> {
			seen.push("generate" + n);
			Context.addResource("events", haxe.io.Bytes.ofString(seen.join(" ")));
		});
		// silent when the program was only checked
		Context.onAfterGenerate(() -> if (sys.FileSystem.exists("state")) Sys.println("after" + n + " " + sys.io.File.getContent("state")));
	}
	#end

	public static macro function install() {
		Context.onTypeNotFound(name -> {
			if (name != "Missing") return null;
			seen.push("missing");
			return macro class Missing { public static var made = 5; };
		});
		Context.onTypeNotFound(name -> {
			if (name != "Missing") return null;
			return macro class Missing { public static var made = -1; };
		});
		register(1);
		register(2);
		return macro null;
	}
}
