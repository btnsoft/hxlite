import haxe.macro.Context;

class Main {
    static macro function probe() {
        var found = try {
            Context.getType("Broken");
            "found";
        } catch (e:Dynamic) "failed";
        return macro $v{found};
    }
    static function main() {
        trace(probe());
        trace(new shape.Entity().name());
    }
}
