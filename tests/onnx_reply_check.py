"""Run the real detector and C++ response check without a gRPC server or database."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "detector"))
import detection_pb2 as pb
from inference import Engine

parser = argparse.ArgumentParser()
parser.add_argument("checker", type=Path)
parser.add_argument("model", type=Path)
parser.add_argument("sample", type=Path)
parser.add_argument("ffmpeg")
args = parser.parse_args()
engine = Engine({"model": str(args.model), "ffmpeg": args.ffmpeg})
boxes = engine.detect(args.sample, .25, [], 10)
reply = pb.DetectReply(job_id="job-7", synthetic=False, model_version=engine.model_version)
for box in boxes:
    reply.detections.add(**box)
reply = pb.DetectReply.FromString(reply.SerializeToString())
data = {
    "jobId": reply.job_id, "synthetic": reply.synthetic,
    "modelVersion": reply.model_version, "cacheHit": reply.cache_hit,
    "detections": [
        {"classId": d.class_id, "label": d.label, "confidence": d.confidence,
         "x": d.x, "y": d.y, "width": d.width, "height": d.height}
        for d in reply.detections
    ],
}
expected = "yolov5n-v7-" + hashlib.sha256(args.model.read_bytes()).hexdigest()[:16]
with tempfile.TemporaryDirectory() as tmp:
    response = Path(tmp) / "reply.json"
    response.write_text(json.dumps(data), encoding="utf8")
    subprocess.run([args.checker.resolve(), "--onnx", response, expected], check=True, timeout=10)
print(f"PASS {expected}, {len(boxes)} detections, protobuf round trip and C++ reply check")
