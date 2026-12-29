from pathlib import Path
import json
TOP=Path(__file__).resolve().parents[1]
def check(value,label):
    if not value:raise ValueError(label)
def save(path,data):
    Path(path).write_text(json.dumps(data,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
