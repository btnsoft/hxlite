abstract W(Int) from Int { @:to static function s(w:W):String return "fl"; }
class Main { static function main() { var y:W = 2; var s:String = y; trace(s); } }
