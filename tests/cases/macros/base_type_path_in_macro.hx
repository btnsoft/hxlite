#if macro
using haxe.macro.TypeTools;
abstract A(haxe.macro.Type.AbstractType) from haxe.macro.Type.AbstractType {
  @:access(haxe.macro.TypeTools) public function f() return this.toTypePath([]);
}
#end
class Main {
  macro static function m() { var a:A = switch haxe.macro.Context.getType("Int") { case TAbstract(r, _): r.get(); case _: null; }; return macro $v{a.f().name}; }
  static function main() trace(m());
}
