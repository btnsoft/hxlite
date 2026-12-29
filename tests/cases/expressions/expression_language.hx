import haxe.ds.*;
using StringTools; using Lambda; using Main.Ext;
enum Tok { TNum(f:Float); TId(s:String); TOp(c:String); TL; TR; TEof; }
enum Ex { Num(f:Float); Var(n:String); Bin(op:Op, a:Ex, b:Ex); Un(op:String, e:Ex); Call(f:String, args:Array<Ex>); Let(n:String, v:Ex, b:Ex); }
enum abstract Op(String) from String to String { var Add = "+"; var Sub = "-"; var Mul = "*"; var Div = "/"; var Pow = "^"; var Lt = "<";
  public var prec(get, never):Int; function get_prec() return switch abstract { case Lt: 1; case Add | Sub: 2; case Mul | Div: 3; case Pow: 4; case _: -1; };
  @:op(A > B) static function gt(a:Op, b:Op):Bool return a.prec > b.prec; }
class Ext { public static function peek<T>(a:Array<T>, ?d:T):Null<T> return a.length == 0 ? d : a[a.length - 1];
  public static inline function also<T>(x:T, f:T->Void):T { f(x); return x; } }
class ParseError extends haxe.Exception { public final at:Int; public function new(m, at, ?p) { super(m, p); this.at = at; } override function toString() return 'ParseError($message @ $at)'; }
class Lexer { static final re = ~/^\s*(?:(\d+(?:\.\d+)?)|([a-zA-Z_]\w*)|([-+*\/^<=,])|(\()|(\)))/;
  final s:String; public var pos(default, null) = 0; var ahead:Null<Tok>;
  public function new(s) this.s = s;
  public function next():Tok { if (ahead != null) { var t = ahead; ahead = null; return t; }
    var rest = s.substr(pos); if (rest.trim() == "") return TEof;
    if (!re.match(rest)) throw new ParseError('bad char ${rest.ltrim().charAt(0)}', pos);
    pos += re.matchedPos().len;
    return if (re.matched(1) != null) TNum(Std.parseFloat(re.matched(1))) else if (re.matched(2) != null) TId(re.matched(2)) else if (re.matched(3) != null) TOp(re.matched(3)) else if (re.matched(4) != null) TL else TR; }
  public function peek():Tok return ahead ?? (ahead = next()); }
class Parser { var lx:Lexer; public function new(s:String) lx = new Lexer(s);
  function expect(t:Tok) { var g = lx.next(); if (!g.equals(t)) throw new ParseError('expected $t got $g', lx.pos); }
  public function parse():Ex { var e = expr(0); switch lx.next() { case TEof: case t: throw new ParseError("trailing " + t.getName(), lx.pos); } return e; }
  function expr(min:Int):Ex { var l = unary();
    while (true) switch lx.peek() { case TOp(o) if ((o : Op).prec > min || ((o : Op) == Pow && (o : Op).prec >= min && min > 0)): lx.next(); l = Bin(o, l, expr((o : Op).prec)); case _: return l; } }
  function unary() return switch lx.peek() { case TOp(c = "-" | "+"): lx.next(); Un(c, unary()); case _: atom(); }
  function atom():Ex return switch lx.next() { case TNum(f): Num(f);
    case TId("let"): var n = switch lx.next() { case TId(n): n; case t: throw new ParseError("name", lx.pos); }; expect(TOp("=")); var v = expr(0); expect(TId("in")); Let(n, v, expr(0));
    case TId(n): switch lx.peek() { case TL: lx.next(); var a = []; while (true) { switch lx.peek() { case TR: lx.next(); break; case TOp(","): lx.next(); case _: a.push(expr(0)); } } Call(n, a); case _: Var(n); }
    case TL: var e = expr(0); expect(TR); e;
    case t: throw new ParseError('unexpected ${t.getName()}', lx.pos); } }
class Main { static final fns:Map<String, Array<Float>->Float> = ["max" => a -> a.fold(Math.max, Math.NEGATIVE_INFINITY), "sum" => a -> a.fold((x, r) -> x + r, 0.), "sqrt" => a -> Math.sqrt(a[0])];
  static function eval(e:Ex, env:Map<String, Float>):Float return switch e { case Num(f): f; case Var(env[_] => v) if (v != null): v; case Var(n): throw 'unbound $n';
    case Bin(op, eval(_, env) => a, eval(_, env) => b): switch op { case Add: a + b; case Sub: a - b; case Mul: a * b; case Div: a / b; case Pow: Math.pow(a, b); case Lt: a < b ? 1 : 0; }
    case Un("-", x): -eval(x, env); case Un(_, x): eval(x, env); case Call(f, a): fns.exists(f) ? fns[f](a.map(eval.bind(_, env))) : throw 'no function $f';
    case Let(n, v, b): var e2 = env.copy(); e2[n] = eval(v, env); eval(b, e2); }
  static function show(e:Ex):String return switch e { case Num(f): '$f'; case Var(n): n; case Bin(op, a, b): '(${show(a)} $op ${show(b)})'; case Un(o, x): o + show(x); case Call(f, a): '$f(${a.map(show).join(", ")})'; case Let(n, v, b): 'let $n = ${show(v)} in ${show(b)}'; }
  static function simp(e:Ex):Ex return switch e { case Bin(Add, simp(_) => a, simp(_) => Num(0)) | Bin(Add, simp(_) => Num(0), simp(_) => a): a; case Bin(Mul, _, Num(0)) | Bin(Mul, Num(0), _): Num(0); case Bin(o, simp(_) => Num(a), simp(_) => Num(b)) if (o == Add || o == Mul): Num(o == Add ? a + b : a * b); case Bin(o, a, b): Bin(o, simp(a), simp(b)); case _: e; }
  static function main() { for (s in ["1 + 2 * 3", "2 ^ 3 ^ 2", "-(4 - 6) * x", "let y = 3 in y * y + max(1, y, 2)", "1 +", "3 $ 4", "sum(1,2,3) / 0", "a b", "zz + 1", "sqrt(16) < 5", "foo(1)", "(1", "0 + x * (2 + 3)", "let 3", "x * 0 + 7"]) try { var e = new Parser(s).parse(); Sys.println('$s => ${show(e)} => ${show(simp(e))} = ${eval(e, ["x" => 5.])}'); } catch (e:ParseError) Sys.println('$s !! $e ${e.at}') catch (e:String) Sys.println('$s ?? $e');
    trace([1, 2].peek(), ([] : Array<Int>).peek(9), [3].also(a -> a.push(4))); trace(Type.enumEq(Bin(Add, Num(1), Var("q")), Bin("+", Num(1), Var("q"))), Bin(Lt, Num(1), Num(2)), (Add : Op) > Mul, Pow > Add); } }
