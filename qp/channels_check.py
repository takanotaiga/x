"""Run the same independent rational replay on the multi-term fixture."""
import sequence_check
from channels import PRESETS,generate

if __name__=="__main__":
    sequence_check.PRESETS=PRESETS
    sequence_check.generate=generate
    sequence_check.main()
