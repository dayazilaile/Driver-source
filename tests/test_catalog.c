#include "../native/repair_catalog.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "check.h"
int main(void) {
    assert(!registry_selection_valid(0));assert(!registry_selection_valid(1u<<REGISTRY_GROUP_COUNT));
    assert(registry_selection_valid((1u<<REGISTRY_GROUP_COUNT)-1));
    unsigned groups=0;
    for (unsigned i=0;i<REGISTRY_TARGET_COUNT;++i) {
        assert(registry_targets[i].group<REGISTRY_GROUP_COUNT);
        assert(wcsncmp(registry_targets[i].key,L"Software\\",9)==0);
        groups |= 1u<<registry_targets[i].group;
    }
    assert(groups==(1u<<REGISTRY_GROUP_COUNT)-1);
    assert(system_task_outcome(2,3010)==TASK_REBOOT);
    assert(system_task_outcome(2,1641)==TASK_REBOOT);
    assert(system_task_outcome(2,0)==TASK_COMPLETED);
    assert(system_task_outcome(2,1)==TASK_FAILED);
    assert(system_task_outcome(5,1)==TASK_REVIEW);
    assert(system_task_outcome(5,2)==TASK_REVIEW);
    assert(system_task_outcome(5,3)==TASK_FAILED);
    assert(system_task_outcome(4,0)==TASK_REBOOT);
    assert(system_task_outcome(99,0)==TASK_FAILED);
    puts("Repair catalog and per-tool outcome checks passed");return 0;
}
