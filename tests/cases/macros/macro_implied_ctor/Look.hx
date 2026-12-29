import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.Type;

class Look {
    #if macro
    static var seen:Array<String> = [];

    static function note(c:ClassType)
        seen.push(c.name + " " + (c.constructor == null ? "none" : haxe.macro.TypeTools.toString(c.constructor.get().type)));
    #end
    public static macro function build():Array<Field> {
        note(Context.getLocalClass().get());
        return null;
    }
    public static macro function all() {
        for (name in ["Base", "Kid", "Grandkid", "Valued", "Empty"])
            note(haxe.macro.TypeTools.getClass(Context.getType("Main." + name)));
        return macro $v{seen.join("\n")};
    }
}
