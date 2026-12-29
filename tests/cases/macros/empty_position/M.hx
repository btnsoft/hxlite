import haxe.macro.Context;
class M { macro public static function f() { var i = Context.getPosInfos(Context.currentPos()); for (k in [0, 1, 5]) trace(Context.makePosition({min:i.min + k, max:i.min + k, file:i.file})); trace(Context.makePosition({min:3, max:4, file:i.file})); return macro null; } }
