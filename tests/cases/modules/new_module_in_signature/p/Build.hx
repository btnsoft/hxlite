package p;

import haxe.macro.Context;

class Build {
    public static macro function build():Array<haxe.macro.Expr.Field> {
        for (f in Context.getLocalClass().get().superClass.t.get().fields.get())
            haxe.macro.TypeTools.toString(f.type);
        return null;
    }
}
