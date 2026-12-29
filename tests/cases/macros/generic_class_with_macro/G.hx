@:generic class G<T> {
  public var v:T;
  public function new(v:T) this.v = v;
  public static macro function m(e:haxe.macro.Expr) return e;
}
