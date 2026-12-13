// The qnxport analyzer, compiled from the same C++ sources as the CLI to WebAssembly.
import * as path from 'path';

export type Severity = 'error' | 'warning' | 'info';

export interface Finding {
  ruleId: string;
  severity: Severity;
  kind: 'include' | 'call' | 'flag' | 'member' | 'path' | 'preprocessor' | 'build';
  title: string;
  suggestion: string;
  docs?: string;
  file: string;
  line: number;
  col: number;
  endCol: number;
  inactive: boolean;
  note?: string;
  /** Mechanical edits that resolve the finding (positions are 0-based, columns in UTF-16 units). */
  fixes?: Fix[];
}

export interface Fix {
  label: string;
  file: string;
  line: number;
  col: number;
  endLine: number;
  endCol: number;
  text: string;
}

export interface Rule {
  id: string;
  kind: Finding['kind'];
  severity: Severity;
  title: string;
  suggestion: string;
  docs?: string;
}

interface Module {
  _qp_scan(text: number, name: number): number;
  _qp_rules(): number;
  _qp_free(p: number): void;
  _malloc(n: number): number;
  _free(p: number): void;
  lengthBytesUTF8(s: string): number;
  stringToUTF8(s: string, p: number, n: number): void;
  UTF8ToString(p: number): string;
}

export class Engine {
  private constructor(private m: Module) {}

  static async load(extensionPath: string): Promise<Engine> {
    // eslint-disable-next-line @typescript-eslint/no-var-requires
    const create = require(path.join(extensionPath, 'dist', 'qnxport-wasm.js')) as () => Promise<Module>;
    return new Engine(await create());
  }

  private str(s: string): number {
    const n = this.m.lengthBytesUTF8(s) + 1;
    const p = this.m._malloc(n);
    this.m.stringToUTF8(s, p, n);
    return p;
  }

  private take(p: number): string {
    const s = this.m.UTF8ToString(p);
    this.m._qp_free(p);
    return s;
  }

  scan(text: string, file: string): Finding[] {
    const t = this.str(text), f = this.str(file);
    try {
      return (JSON.parse(this.take(this.m._qp_scan(t, f))) as { findings: Finding[] }).findings;
    } finally {
      this.m._free(t);
      this.m._free(f);
    }
  }

  rules(): Rule[] {
    return JSON.parse(this.take(this.m._qp_rules()));
  }
}
