import haxe.macro.Context;
import haxe.macro.TypeTools;

class Look {
	public static macro function interfaces(name:String) {
		var all = TypeTools.getClass(Context.getType(name)).interfaces;
		return macro $v{[for (i in all) i.t.get().name].join(" ")};
	}
}
