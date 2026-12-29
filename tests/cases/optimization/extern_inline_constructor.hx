class V {
  public final x:Float;
  public extern inline function new(x:Float) this.x = x;
  public static extern inline function make(x:Float):V return new V(x * 2);
}
class Main { static function main() { final v = V.make(1.5); trace(v.x); } }
